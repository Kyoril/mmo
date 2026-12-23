// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player.h"
#include "shard_directory.h"
#include "binary_io/vector_sink.h"
#include "game_protocol/client_opcodes.h"
#include "game_protocol/node_ticket.h"
#include "character_name.h"
#include "character_order.h"
#include "character_snapshot.h"
#include "character_start.h"
#include "player_manager.h"
#include "world_manager.h"
#include "shard_service.h"
#include "world.h"
#include "login_connector.h"
#include "database.h"
#include "version.h"
#include "shutdown_manager.h"
#include "instance_reset.h"

#include "base/chat_text.h"
#include "base/crash_context.h"
#include "base/random.h"
#include "base/sha1.h"
#include "log/default_log_levels.h"
#include "math/vector3.h"
#include "math/degree.h"
#include "proto_data/project.h"

#include <functional>
#include <algorithm>
#include <cctype>

#include "guild_mgr.h"
#include "modules/realm_module.h"
#include "chat_channel_mgr.h"
#include "player_group.h"
#include "time_of_day_manager.h"
#include "game/time_of_day.h"
#include "game/gm_level.h"
#include "game/gm_flags.h"
#include "game/shutdown_countdown.h"
#include "game/shard_list.h"
#include "game/world_closing_notice.h"
#include "base/utilities.h"
#include "game/chat_type.h"
#include "game/guild_info.h"
#include "game/object_info.h"
#include "game/quest_info.h"
#include "game/character_customization/character_height.h"
#include "game/character_customization/customizable_avatar_definition.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/racial_spells.h"

namespace mmo
{
	Player::Player(
		TimerQueue &timerQueue,
		PlayerManager &playerManager,
		WorldManager &worldManager,
		LoginConnector &loginConnector,
		AsyncDatabase &database,
		std::shared_ptr<Client> connection,
		String address,
		const proto::Project &project,
		IdGenerator<uint64> &groupIdGenerator,
		GuildMgr &guildMgr,
		RealmModules &modules,
		ChannelMgr &channelMgr,
		TimeOfDayManager &timeOfDayManager,
		ShardService &shardService)
		: m_timerQueue(timerQueue), m_manager(playerManager), m_worldManager(worldManager), m_loginConnector(loginConnector), m_database(database), m_project(project), m_groupIdGenerator(groupIdGenerator), m_connection(std::move(connection)), m_address(std::move(address)), m_accountId(0), m_guildMgr(guildMgr), m_modules(modules), m_channelMgr(channelMgr), m_timeOfDayManager(timeOfDayManager), m_shardService(shardService)
	{
		// Generate random seed for packet header encryption & decryption
		std::uniform_int_distribution<uint32> dist;
		m_seed = dist(RandomGenerator);

		m_connection->setListener(*this);
	}

	void Player::Kick(const std::optional<auth::SessionKickReason> reason)
	{
		DLOG("Kicking player with account " << GetAccountName() << " (" << GetAccountId() << ")");

		// Sent before Destroy(): the connection defers its shutdown while a write is in flight, so
		// this reaches the client ahead of the disconnect rather than racing it.
		if (reason && m_connection)
		{
			m_connection->sendSinglePacket([reason](game::OutgoingPacket& packet) {
				packet.Start(game::realm_client_packet::KickReason);
				packet << io::write<uint8>(*reason);
				packet.Finish();
			});
		}

		Destroy();
	}

	void Player::Destroy()
	{
		// Everything below assumes it runs once: m_connection is released at the end, so a second
		// pass would dereference a null pointer, and the guild/friend/group notifications would go
		// out twice. The kick paths that reach here have multiplied with duplicate-login
		// displacement, so the guard is no longer a theoretical one.
		if (m_destroyed)
		{
			return;
		}
		m_destroyed = true;

		AbortShardChange();

		// Save action bar (under the class it currently belongs to)
		SaveActionButtonsIfPending();

		// Decline group invite if any
		if (m_inviterGuid != 0)
		{
			DeclineGroupInvite();
		}

		// GMs ghosting this character lose their link with it
		EndGhostLinksToMe();

		// Notify the group that the player is leaving
		if (m_group && m_characterData)
		{
			m_group->NotifyMemberDisconnected(m_characterData->characterId);
		}

		// Let the modules know the character is leaving (friends and guild see it go offline)
		if (m_characterData)
		{
			m_modules.OnLeftWorld(*this);
		}

		// Remove the player from any chat channels it is in (in-memory only; persisted
		// membership is unaffected so the player rejoins the same channels next login).
		LeaveAllChatChannels();

		// A join that is on its way cannot be taken back, so the leave follows right behind it.
		// Otherwise the character would stay in the world without a player.
		if (const auto world = GetOwningWorld(); world && m_characterData)
		{
			world->Leave(m_characterData->characterId, auth::world_left_reason::Disconnect);
		}

		LeaveLoginQueue();
		if (m_characterData)
		{
			m_shardService.CancelQueue(m_characterData->characterId);
			m_shardService.OnLeft(m_characterData->characterId, m_isInGame);
		}

		m_connection->resetListener();
		m_connection->close();
		m_connection.reset();

		m_manager.PlayerDisconnected(*this);
	}

	void Player::DoCharEnum()
	{
		// RequestHandler
		std::weak_ptr weakThis{shared_from_this()};
		auto handler = [weakThis](std::optional<std::vector<CharacterView>> result)
		{
			if (auto strongThis = weakThis.lock())
			{
				// The query failed (database error, or a schema the migrations have not caught up
				// with). There is no error variant of CharEnum, and an empty list would tell the
				// player their characters are gone, so end the session instead: the client shows its
				// realm-disconnected dialog rather than waiting for a list that never comes.
				if (!result)
				{
					ELOG("Failed to load the character list for account " << strongThis->GetAccountId() << ", disconnecting the session");
					strongThis->Kick(std::nullopt);
					return;
				}

				// Lock around m_characterViews
				{
					std::scoped_lock lock{strongThis->m_charViewMutex};

					// Copy character view data
					strongThis->m_characterViews.clear();
					strongThis->m_characterOrder.clear();
					for (auto &charView : result.value())
					{
						// Resolve display id from race/class (TODO: Maybe do this somewhere else or differently? This seems like a wrong place to do this, but it works :/)
						if (const auto *raceEntry = strongThis->m_project.races.getById(charView.GetRaceId()))
						{
							charView.SetDisplayId(charView.GetGender() == Male ? raceEntry->malemodel() : raceEntry->femalemodel());
						}

						strongThis->m_characterViews[charView.GetGuid()] = charView;
						strongThis->m_characterOrder.push_back(charView.GetGuid());
					}
				}

				// Send result data to requesting client
				strongThis->GetConnection().sendSinglePacket([&result, &strongThis](game::OutgoingPacket &outPacket)
															 {
						outPacket.Start(game::realm_client_packet::CharEnum);
						outPacket << io::write_dynamic_range<uint8>(*result);
						outPacket << io::write<uint64>(strongThis->m_timeOfDayManager.GetTimeOfDay());
						outPacket.Finish(); });
			}
			else
			{
				WLOG("Could not send char list (client no longer available!)");
			}
		};

		// Testing...
		DLOG("Requesting char list for account " << m_accountId << "...");

		// Execute
		ASSERT(m_accountId != 0);
		m_database.asyncRequestKeyed(m_accountId, std::move(handler), &IDatabase::GetCharacterViewsByAccountId, m_accountId);
	}

	void Player::OnGroupLoaded(PlayerGroup &group)
	{
		m_onGroupLoaded.disconnect();

		ASSERT(group.IsLoaded());
		group.SendUpdate();

		if (auto world = GetWorld())
		{
			NotifyWorldOfGroup(*world);
		}
	}

	void Player::SyncCharacterGroupId()
	{
		ASSERT(m_characterData);

		// groupId is only read from the database at login; joining, leaving or creating a group during
		// the session never updates it. The world node spawns the character into that group, so a stale
		// 0 after a map transfer left party members groupless in the new instance - solo loot rules.
		// m_group is also set while an invitation is pending, so membership is checked explicitly.
		if (!m_group)
		{
			m_characterData->groupId = 0;
			return;
		}

		// A group still loading from the database at login has no leader yet; the id read from the
		// database is right then, and OnGroupLoaded tells the world node the rest.
		if (!m_group->IsCreated())
		{
			return;
		}

		m_characterData->groupId = m_group->IsMember(m_characterData->characterId) ? m_group->GetId() : 0;
	}

	void Player::NotifyWorldOfGroup(World& world) const
	{
		ASSERT(m_group);

		const uint64 characterId = m_characterData->characterId;
		const auto lootMethod = static_cast<uint8>(m_group->GetLootMethod());
		const uint8 lootThreshold = m_group->GetLootThreshold();
		world.NotifyPlayerGroupChanged(characterId, m_group->GetId(), lootMethod, lootThreshold);

		// The group change carries no loot master. Without this, the world node of a member who joined
		// or logged in knows master loot is on but not who the master is - and nobody could loot.
		world.NotifyPlayerGroupLootMethodChanged(characterId, lootMethod, m_group->GetLootMasterGuid(), lootThreshold);
	}

	void Player::connectionLost()
	{
		ILOG("Client " << m_address << " disconnected");
		Destroy();
	}

	void Player::connectionMalformedPacket()
	{
		ILOG("Client " << m_address << " sent malformed packet");

		Destroy();
	}

	PacketParseResult Player::connectionPacketReceived(game::IncomingPacket &packet)
	{
		const auto packetId = packet.GetId();
		const CrashContextScope crashContext("client packet 0x%04x from account %llu '%s', character 0x%016llx",
			static_cast<uint32>(packetId), static_cast<unsigned long long>(m_accountId), m_accountName.c_str(),
			static_cast<unsigned long long>(GetCharacterGuid()));
		if (packetId == game::client_realm_packet::KeepAlive)
		{
			return PacketParseResult::Pass;
		}

		PacketHandler handler = nullptr;

		{
			// Lock packet handler access
			std::scoped_lock lock{m_packetHandlerMutex};

			// Check for packet handlers
			const auto handlerIt = m_packetHandlers.find(packetId);
			if (handlerIt == m_packetHandlers.end())
			{
				if (HoldPacket(packet))
				{
					return PacketParseResult::Pass;
				}

				WLOG("Packet 0x" << std::hex << static_cast<uint32>(packetId) << " is either unhandled or simply currently not handled");
				return PacketParseResult::Pass;
			}

			handler = handlerIt->second;
		}

		// Execute the packet handler and return the result
		return handler(packet);
	}

	bool Player::HoldPacket(const game::IncomingPacket& packet)
	{
		constexpr size_t maxHeldBytes = 256 * 1024;

		const game::ClientOpcodeInfo* info = game::GetClientOpcodeInfo(packet.GetId());
		if (m_entry.GetPhase() != WorldEntry::Phase::Prepared || !info || info->target != game::PacketTarget::Realm)
		{
			return false;
		}

		std::vector<char> data;
		io::VectorSink sink(data);
		io::Writer writer(sink);
		writer << io::write<uint16>(packet.GetId()) << io::write<uint32>(packet.GetSize());
		if (m_heldPacketBytes + data.size() + packet.GetSize() > maxHeldBytes)
		{
			return false;
		}

		const char* const body = static_cast<const io::MemorySource*>(packet.getSource())->getPosition();
		data.insert(data.end(), body, body + packet.GetSize());
		m_heldPacketBytes += data.size();
		m_heldPackets.push_back(std::move(data));
		return true;
	}

	void Player::ReplayHeldPackets()
	{
		m_heldPacketBytes = 0;
		for (const std::vector<char>& data : std::exchange(m_heldPackets, {}))
		{
			if (m_destroyed)
			{
				return;
			}

			io::MemorySource source(data.data(), data.data() + data.size());
			game::IncomingPacket packet;
			if (game::IncomingPacket::Start(packet, source) != receive_state::Complete ||
				connectionPacketReceived(packet) == PacketParseResult::Disconnect)
			{
				Destroy();
				return;
			}
		}
	}

	PacketParseResult Player::OnAuthSession(game::IncomingPacket &packet)
	{
		ClearPacketHandler(game::client_realm_packet::AuthSession);

		// Read packet data
		uint32 localeFourCC = 0;
		if (!(packet >> io::read<uint32>(m_build) >> io::read_container<uint8>(m_accountName) >> io::read<uint32>(m_clientSeed) >> io::read_range(m_clientHash) >> io::read<uint32>(localeFourCC)))
		{
			ELOG("Could not read LogonChallenge packet from a game client");
			return PacketParseResult::Disconnect;
		}

		// Remember the client's locale so game-data queries can be served in the correct language.
		m_locale = LocaleIndexFromFourCC(localeFourCC);
		DLOG("Client locale: " << LocaleCode(m_locale));

		// Verify the client build immediately for validity
		if (m_build != mmo::Revision)
		{
#ifdef _DEBUG
			WLOG("Client is using a different build than the realm server (C " << m_build << ", S " << Revision << "). There might be incompatibilities");
#elif 0 // Replace with else to disable incompatible client builds on this realm in release builds
			ELOG("Client is using unsupported client build " << m_build);
			return PacketParseResult::Disconnect;
#endif
		}

		// Setup a weak callback handler
		std::weak_ptr weakThis{shared_from_this()};
		auto callbackHandler = [weakThis](const bool succeeded, const uint64 accountId, const uint8 gmLevel, const BigNumber &sessionKey, const std::vector<std::string>& features)
		{
			// Obtain strong reference to see if the client connection is still valid
			if (const auto strongThis = weakThis.lock())
			{
				// Handle success cases
				if (succeeded)
				{
					// Store session key, GM level and account features
					strongThis->m_accountId = accountId;
					strongThis->m_gmLevel = gmLevel;
					strongThis->m_accountFeatures = features;

					// An account may hold only one session on this realm. The login server
					// broadcasts a kick when an account logs in again, but this local check is
					// what covers the two cases the broadcast cannot: this realm having been
					// disconnected from the login server when it went out, and this session
					// arriving before it does. Done before InitializeSession so the displaced
					// session is gone by the time this one is usable.
					strongThis->m_manager.KickOtherSessionsForAccount(accountId, *strongThis,
						auth::session_kick_reason::LoggedInElsewhere);

					strongThis->InitializeSession(sessionKey);
				}
				else
				{
					// The login server denied this client (e.g. missing a required realm feature, or an
					// invalid session). Notify the game client so it can show an error and return to the
					// realm list. The client closes the connection upon receiving this failure.
					DLOG("CLIENT_AUTH_SESSION: Error");

					strongThis->m_connection->sendSinglePacket([](game::OutgoingPacket& packet)
					{
						packet.Start(game::realm_client_packet::AuthSessionResponse);
						packet << io::write<uint8>(game::auth_result::FailNoAccess);
						packet.Finish();
					});
				}
			}
		};

		// Since we can't verify the client hash, as we don't have the client's session key just yet,
		// we need to ask the login server for verification.
		if (!m_loginConnector.QueueClientAuthSession(m_accountName, m_clientSeed, m_seed, m_clientHash, callbackHandler))
		{
			// Could not queue session, there is probably something wrong with the login server
			// connection, so we close the client connection at this point
			return PacketParseResult::Disconnect;
		}

		// Everything has been done on our end, the client will be notified once the login server
		// has processed the request we just made
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnCharEnum(game::IncomingPacket &packet)
	{
		DoCharEnum();

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnEnterWorld(game::IncomingPacket &packet)
	{
		EnableEnterWorldPacket(false);

		uint64 guid = 0;
		if (!(packet >> io::read<uint64>(guid)))
		{
			return PacketParseResult::Disconnect;
		}

		ILOG("Client wants to enter the world with character 0x" << std::hex << guid << "...");

		// The waiting character keeps its position and uses the place held for it.
		if (guid != m_queuedCharacterGuid)
		{
			LeaveLoginQueue();
		}

		// A player who comes back quickly can be here before their previous world node saved the
		// character. If that node hangs, give up at some point instead of waiting forever.
		constexpr GameTime ReleaseTimeout = constants::OneSecond * 15;

		std::weak_ptr weakThis = shared_from_this();
		const auto answered = std::make_shared<bool>(false);
		m_worldManager.GetCharacterOwnership().WhenReleased(guid, [weakThis, answered, guid]()
		{
			const auto strongThis = weakThis.lock();
			if (*answered || !strongThis || strongThis->m_destroyed)
			{
				return;
			}

			*answered = true;
			strongThis->LoadCharacter(guid);
		});

		if (!*answered)
		{
			m_timerQueue.AddEvent([weakThis, answered, guid]()
			{
				const auto strongThis = weakThis.lock();
				if (*answered || !strongThis || strongThis->m_destroyed)
				{
					return;
				}

				*answered = true;
				ELOG("Character " << log_hex_digit(guid) << " was not released by its previous world node in time");
				strongThis->OnWorldJoinFailed(game::player_login_response::NoWorldServer);
			}, m_timerQueue.GetNow() + ReleaseTimeout);
		}

		return PacketParseResult::Pass;
	}

	void Player::LoadCharacter(const uint64 guid)
	{
		std::weak_ptr weakThis = shared_from_this();
		auto handler = [weakThis](const std::optional<CharacterData> &characterData)
		{
			const auto strongThis = weakThis.lock();
			if (!strongThis)
			{
				return;
			}

			if (!characterData)
			{
				strongThis->OnCharacterData(characterData);
				return;
			}

			// The modules load what they hand to the world node with the join (stored pets) first.
			strongThis->m_modules.OnCharacterLoading(*strongThis, characterData->characterId, [weakThis, characterData]()
			{
				if (const auto loadedThis = weakThis.lock())
				{
					loadedThis->OnCharacterData(characterData);
				}
			});
		};

		// A failed load (a database error, a missing migration) must still answer the client, or
		// it stays on the loading screen with its enter-world request never answered.
		auto failureHandler = [weakThis, guid]()
		{
			const auto strongThis = weakThis.lock();
			if (!strongThis)
			{
				return;
			}

			ELOG("Could not load character 0x" << std::hex << guid << " to enter the world (database error)");
			strongThis->OnWorldJoinFailed(game::player_login_response::NoWorldServer);
		};

		m_database.asyncRequestKeyedOrFail(guid, std::move(handler), std::move(failureHandler), &IDatabase::CharacterEnterWorld, guid, m_accountId);
	}

	PacketParseResult Player::OnCheckCharacterName(game::IncomingPacket &packet)
	{
		std::string characterName;
		if (!(packet >> io::read_container<uint8>(characterName)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!IsValidCharacterName(characterName))
		{
			SendCharacterNameChecked(characterName, game::character_name_result::Invalid);
			return PacketParseResult::Pass;
		}

		// However fast a client asks, it keeps the database busy with one lookup at most. Only the latest
		// name matters, so names in between are dropped.
		if (m_nameCheckRunning)
		{
			m_nextNameCheck = std::move(characterName);
			return PacketParseResult::Pass;
		}

		CheckCharacterName(characterName);
		return PacketParseResult::Pass;
	}

	void Player::CheckCharacterName(const std::string& name)
	{
		m_nameCheckRunning = true;

		std::weak_ptr weakThis{shared_from_this()};
		auto handler = [weakThis, name](const std::optional<bool>& inUse)
		{
			const auto strongThis = weakThis.lock();
			if (!strongThis)
			{
				return;
			}

			strongThis->m_nameCheckRunning = false;
			if (strongThis->m_nextNameCheck)
			{
				const std::string nextName = std::move(*strongThis->m_nextNameCheck);
				strongThis->m_nextNameCheck.reset();
				strongThis->CheckCharacterName(nextName);
				return;
			}

			// Without an answer the client leaves the decision to the creation itself
			if (inUse)
			{
				strongThis->SendCharacterNameChecked(name, *inUse ? game::character_name_result::InUse : game::character_name_result::Available);
			}
		};

		m_database.asyncRequestKeyed(m_accountId, std::move(handler), &IDatabase::IsCharacterNameInUse, name, m_accountId);
	}

	void Player::SendCharacterNameChecked(const std::string& name, const game::character_name_result::Type result)
	{
		GetConnection().sendSinglePacket([&name, result](game::OutgoingPacket &outPacket)
		{
			outPacket.Start(game::realm_client_packet::CharacterNameChecked);
			outPacket
				<< io::write_dynamic_range<uint8>(name)
				<< io::write<uint8>(result);
			outPacket.Finish();
		});
	}

	PacketParseResult Player::OnCreateChar(game::IncomingPacket &packet)
	{
		uint8 race = 0, characterClass = 0, gender = 0;
		std::string characterName;
		AvatarConfiguration configuration;
		if (!(packet >> io::read_container<uint8>(characterName) >> io::read<uint8>(race) >> io::read<uint8>(characterClass) >> io::read<uint8>(gender) >> configuration))
		{
			return PacketParseResult::Disconnect;
		}

		// Check input parameters for invalid values
		if (gender > 1)
		{
			GetConnection().sendSinglePacket([](game::OutgoingPacket &outPacket)
											 {
					outPacket.Start(game::realm_client_packet::CharCreateResponse);
					outPacket << io::write<uint8>(game::char_create_result::Error);
					outPacket.Finish(); });
			return PacketParseResult::Pass;
		}

		// Reject names that contain anything other than letters (no spaces, digits, symbols).
		// The name is UTF-8: a German umlaut is two bytes but counts as one letter.
		if (!IsValidCharacterName(characterName))
		{
			WLOG("Character creation rejected: invalid name '" << characterName << "'");
			GetConnection().sendSinglePacket([](game::OutgoingPacket &outPacket)
											 {
					outPacket.Start(game::realm_client_packet::CharCreateResponse);
					outPacket << io::write<uint8>(game::char_create_result::Error);
					outPacket.Finish(); });
			return PacketParseResult::Pass;
		}

		// Check if given character class exists
		const auto *classInstance = m_project.classes.getById(characterClass);
		if (classInstance == nullptr)
		{
			ELOG("Unable to find character class " << log_hex_digit(characterClass));
			GetConnection().sendSinglePacket([](game::OutgoingPacket &outPacket)
											 {
					outPacket.Start(game::realm_client_packet::CharCreateResponse);
					outPacket << io::write<uint8>(game::char_create_result::Error);
					outPacket.Finish(); });
			return PacketParseResult::Pass;
		}

		const auto *raceEntry = m_project.races.getById(race);
		if (raceEntry == nullptr)
		{
			ELOG("Unable to find character race " << log_hex_digit(race));
			GetConnection().sendSinglePacket([](game::OutgoingPacket &outPacket)
											 {
					outPacket.Start(game::realm_client_packet::CharCreateResponse);
					outPacket << io::write<uint8>(game::char_create_result::Error);
					outPacket.Finish(); });
			return PacketParseResult::Pass;
		}

		// Reject disabled races and classes
		if (classInstance->has_disabled() && classInstance->disabled())
		{
			WLOG("Character creation rejected: class " << log_hex_digit(characterClass) << " is disabled");
			GetConnection().sendSinglePacket([](game::OutgoingPacket &outPacket)
											 {
					outPacket.Start(game::realm_client_packet::CharCreateResponse);
					outPacket << io::write<uint8>(game::char_create_result::Disabled);
					outPacket.Finish(); });
			return PacketParseResult::Pass;
		}

		if (raceEntry->has_disabled() && raceEntry->disabled())
		{
			WLOG("Character creation rejected: race " << log_hex_digit(race) << " is disabled");
			GetConnection().sendSinglePacket([](game::OutgoingPacket &outPacket)
											 {
					outPacket.Start(game::realm_client_packet::CharCreateResponse);
					outPacket << io::write<uint8>(game::char_create_result::Disabled);
					outPacket.Finish(); });
			return PacketParseResult::Pass;
		}

		// Enforce explicit race/class legality (multi-class system). Races that define an
		// allowedClasses list reject any class outside it; races without a list keep the legacy
		// behaviour (legality inferred from class-specific initial data, validated client-side).
		if (raceEntry->allowedclasses_size() > 0)
		{
			bool classAllowedForRace = false;
			for (const uint32 allowedClassId : raceEntry->allowedclasses())
			{
				if (allowedClassId == classInstance->id())
				{
					classAllowedForRace = true;
					break;
				}
			}

			if (!classAllowedForRace)
			{
				WLOG("Character creation rejected: class " << log_hex_digit(characterClass) << " is not allowed for race " << log_hex_digit(race));
				GetConnection().sendSinglePacket([](game::OutgoingPacket &outPacket)
												 {
						outPacket.Start(game::realm_client_packet::CharCreateResponse);
						outPacket << io::write<uint8>(game::char_create_result::Error);
						outPacket.Finish(); });
				return PacketParseResult::Pass;
			}
		}

		// Get model
		const uint32 modelId = gender == 0 ? raceEntry->malemodel() : raceEntry->femalemodel();
		const proto::ModelDataEntry *model = m_project.models.getById(modelId);
		if (!model)
		{
			ELOG("Unable to find model data for model " << log_hex_digit(modelId));
			GetConnection().sendSinglePacket([](game::OutgoingPacket &outPacket)
											 {
					outPacket.Start(game::realm_client_packet::CharCreateResponse);
					outPacket << io::write<uint8>(game::char_create_result::Error);
					outPacket.Finish(); });
			return PacketParseResult::Pass;
		}

		// TODO: Load avatar definition and validate chosen property values

		// Never trust the height the client sent
		const character_height::Limits heightLimits = character_height::GetLimits(*raceEntry);
		character_height::SetScale(configuration, character_height::GetScale(configuration, heightLimits), heightLimits);

		std::weak_ptr weakThis{shared_from_this()};
		auto handler = [weakThis](const std::optional<CharCreateResult> &result)
		{
			if (const auto strongThis = weakThis.lock())
			{
				if (!result)
				{
					ELOG("Character creation failed due to an exception!");
					strongThis->GetConnection().sendSinglePacket([](game::OutgoingPacket &outPacket)
																 {
							// TODO: This is not correct because we don't know if NameInUse is really the exact error
							outPacket.Start(game::realm_client_packet::CharCreateResponse);
							outPacket << io::write<uint8>(game::char_create_result::NameInUse);
							outPacket.Finish(); });
					return;
				}

				if (result.value() == CharCreateResult::Success)
				{
					strongThis->DoCharEnum();
					return;
				}

				strongThis->GetConnection().sendSinglePacket([&result](game::OutgoingPacket &outPacket)
															 {
						// TODO: This is not correct because we don't know if NameInUse is really the exact error
						outPacket.Start(game::realm_client_packet::CharCreateResponse);
						outPacket << io::write<uint8>(
							result.value() == CharCreateResult::NameAlreadyInUse ? game::char_create_result::NameInUse : game::char_create_result::Error);
						outPacket.Finish(); });
			}
		};

		// TODO: Load real start values from static game data instead of hard code it here. However,
		// the infrastructure isn't read yet.
		const uint32 level = 1;
		const uint32 map = raceEntry->startmap();
		const Vector3 position(raceEntry->startposx(), raceEntry->startposy(), raceEntry->startposz());
		const Degree rotation(GetRaceStartFacing(*raceEntry));

		// Setup a temporary player object
		GamePlayerS player(m_project, m_timerQueue);
		player.Initialize();
		player.SetClass(*classInstance);
		player.SetRace(*raceEntry);
		player.SetGender(gender);
		player.SetLevel(1);

		const uint32 hp = player.GetMaxHealth();
		const uint32 mana = player.Get<uint32>(object_fields::MaxMana);
		const uint32 rage = 0;
		const uint32 energy = player.Get<uint32>(object_fields::MaxEnergy);

		// Item data
		uint8 bagSlot = 0;
		std::vector<ItemData> items;
		std::set<uint16> usedSlots;

		// Add initial items
		auto it1 = raceEntry->initialitems().find(classInstance->id());
		if (it1 != raceEntry->initialitems().end())
		{
			for (int i = 0; i < it1->second.items_size(); ++i)
			{
				const auto *item = m_project.items.getById(it1->second.items(i));
				if (!item)
				{
					continue;
				}

				// Get slot for this item
				uint16 slot = 0xffff;
				switch (item->inventorytype())
				{
				case inventory_type::Head:
					slot = player_equipment_slots::Head;
					break;
				case inventory_type::Neck:
					slot = player_equipment_slots::Neck;
					break;
				case inventory_type::Shoulders:
					slot = player_equipment_slots::Shoulders;
					break;
				case inventory_type::Body:
					slot = player_equipment_slots::Body;
					break;
				case inventory_type::Chest:
				case inventory_type::Robe:
					slot = player_equipment_slots::Chest;
					break;
				case inventory_type::Waist:
					slot = player_equipment_slots::Waist;
					break;
				case inventory_type::Legs:
					slot = player_equipment_slots::Legs;
					break;
				case inventory_type::Feet:
					slot = player_equipment_slots::Feet;
					break;
				case inventory_type::Wrists:
					slot = player_equipment_slots::Wrists;
					break;
				case inventory_type::Hands:
					slot = player_equipment_slots::Hands;
					break;
				case inventory_type::Finger:
					slot = player_equipment_slots::Finger1;
					if (usedSlots.contains(slot))
					{
						slot = player_equipment_slots::Finger2;
					}
					break;
				case inventory_type::Trinket:
					slot = player_equipment_slots::Trinket1;
					if (usedSlots.contains(slot))
					{
						slot = player_equipment_slots::Trinket2;
					}
					break;
				case inventory_type::Weapon:
				case inventory_type::TwoHandedWeapon:
				case inventory_type::MainHandWeapon:
					slot = player_equipment_slots::Mainhand;
					break;
				case inventory_type::Shield:
				case inventory_type::OffHandWeapon:
				case inventory_type::Holdable:
					slot = player_equipment_slots::Offhand;
					break;
				case inventory_type::Ranged:
				case inventory_type::Thrown:
					slot = player_equipment_slots::Ranged;
					break;
				case inventory_type::Cloak:
					slot = player_equipment_slots::Back;
					break;
				case inventory_type::Tabard:
					slot = player_equipment_slots::Tabard;
					break;

				default:
				{
					if (bagSlot < player_inventory_pack_slots::Count_)
					{
						slot = player_inventory_pack_slots::Start + (bagSlot++);
					}
					break;
				}
				}

				if (slot != 0xffff)
				{
					if (usedSlots.contains(slot))
					{
						if (bagSlot < player_inventory_pack_slots::Count_)
						{
							slot = player_inventory_pack_slots::Start + (bagSlot++);
						}
						else
						{
							WLOG("Skipped creating item " << item->id() << " because there is not enough space to create this item!");
							continue;
						}
					}

					// Mark slot as used
					usedSlots.emplace(slot);

					ItemData itemData;
					itemData.entry = item->id();
					itemData.durability = item->durability();
					itemData.slot = slot | 0xFF00;
					itemData.stackCount = 1;
					items.emplace_back(itemData);
				}
			}
		}

		std::map<uint8, ActionButton> actionButtons;

		std::vector<uint32> spellIds;
		spellIds.reserve(classInstance->spells().size() + raceEntry->racialspells().size());
		for (const auto &spell : classInstance->spells())
		{
			const proto::SpellEntry *spellEntry = m_project.spells.getById(spell.spell());
			if (spellEntry && actionButtons.size() < ActionButtonsPerBar && IsActionBarAbility(*spellEntry))
			{
				actionButtons[actionButtons.size()] = ActionButton{static_cast<uint16>(spell.spell()), action_button_type::Spell};
			}

			if (spell.level() <= level)
			{
				spellIds.push_back(spell.spell());
			}
		}

		// Grant the initial class's class-change spell so the player can switch back to this class
		// after switching away. Additional classes are unlocked in-game by learning their spells.
		if (classInstance->has_class_change_spell() && classInstance->class_change_spell() != 0)
		{
			const uint32 classChangeSpell = classInstance->class_change_spell();
			if (std::find(spellIds.begin(), spellIds.end(), classChangeSpell) == spellIds.end())
			{
				spellIds.push_back(classChangeSpell);
			}
		}

		// Racial spells are known by every character of the race, regardless of class. Racial
		// abilities follow the class abilities on the action bar.
		for (const uint32 racialSpellId : AppendRacialSpells(*raceEntry, m_project.spells, spellIds))
		{
			const proto::SpellEntry *spellEntry = m_project.spells.getById(racialSpellId);
			if (spellEntry && actionButtons.size() < ActionButtonsPerBar && IsActionBarAbility(*spellEntry))
			{
				actionButtons[actionButtons.size()] = ActionButton{static_cast<uint16>(racialSpellId), action_button_type::Spell};
			}
		}

		// Each spell which isn't a passive should (for now) be placed on the action bar
		DLOG("Creating new character named '" << characterName << "' for account 0x" << std::hex << m_accountId << " (Race: " << raceEntry->id() << "; Class: " << classInstance->id() << "; Gender: " << (uint16)gender << ")...");
		m_database.asyncRequestKeyed(this->m_accountId, std::move(handler), &IDatabase::CreateCharacter, characterName, this->m_accountId, map, level, hp, gender, race, characterClass, position, rotation,
								spellIds, mana, rage, energy, actionButtons, configuration, items);

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnDeleteChar(game::IncomingPacket &packet)
	{
		ASSERT(IsAuthenticated());

		uint64 charGuid = 0;
		if (!(packet >> io::read<uint64>(charGuid)))
		{
			return PacketParseResult::Disconnect;
		}

		// Lock around m_characterViews
		std::scoped_lock lock{m_charViewMutex};

		// Check if such a character exists
		const auto charIt = m_characterViews.find(charGuid);
		if (charIt == m_characterViews.end())
		{
			WLOG("Tried to delete character 0x" << std::hex << charGuid << " which doesn't exist or belong to the players account!");
			return PacketParseResult::Disconnect;
		}

		// Handle group membership before deletion
		HandleCharacterGroupOnDelete(charGuid);

		// Let the modules clean up data that refers to the character (friend lists, guild membership)
		m_modules.OnCharacterDeleting(*this, charGuid);

		// Database callback handler
		std::weak_ptr weakThis{shared_from_this()};
		auto handler = [weakThis](const bool success)
		{
			if (const auto strongThis = weakThis.lock())
			{
				if (!success)
				{
					ELOG("Failed to delete character!");
				}

				strongThis->DoCharEnum();
			}
		};

		DLOG("Deleting character 0x" << std::hex << charGuid << " from account 0x" << std::hex << m_accountId << "...");
		m_database.asyncRequestKeyed<void>(charGuid, [charGuid](auto &&database)
									  { database->DeleteCharacter(charGuid); }, std::move(handler));

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnSetCharacterOrder(game::IncomingPacket &packet)
	{
		ASSERT(IsAuthenticated());

		uint8 count = 0;
		if (!(packet >> io::read<uint8>(count)))
		{
			return PacketParseResult::Disconnect;
		}

		std::vector<uint64> orderedGuids(count);
		for (uint64 &guid : orderedGuids)
		{
			if (!(packet >> io::read<uint64>(guid)))
			{
				return PacketParseResult::Disconnect;
			}
		}

		{
			// Lock around m_characterViews
			std::scoped_lock lock{m_charViewMutex};

			std::set<uint64> owned;
			for (const auto &entry : m_characterViews)
			{
				owned.insert(entry.first);
			}

			if (!IsValidCharacterOrder(orderedGuids, owned))
			{
				WLOG("Received an invalid character order from account 0x" << std::hex << m_accountId);
				return PacketParseResult::Pass;
			}

			if (orderedGuids == m_characterOrder)
			{
				// Already the stored order: nothing to write.
				return PacketParseResult::Pass;
			}

			m_characterOrder = orderedGuids;
		}

		const uint64 accountId = m_accountId;
		m_database.asyncRequestKeyed<void>(accountId, [accountId, orderedGuids = std::move(orderedGuids)](auto &&database)
										   { database->SetCharacterOrder(accountId, orderedGuids); }, [](const bool success)
										   {
			if (!success)
			{
				ELOG("Failed to save character order!");
			} });

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnProxyPacket(game::IncomingPacket &packet)
	{
		const auto strongWorld = m_world.lock();
		if (!strongWorld)
		{
			WLOG("Received proxy packet " << log_hex_digit(packet.GetId()) << " from character without a world!");
			return PacketParseResult::Pass;
		}

		if (m_entry.IsDirect())
		{
			WLOG("Ignoring packet " << packet.GetId() << " of " << m_characterData->name << ": it belongs on the connection to the world node");
			return PacketParseResult::Pass;
		}

		if (!game::IsAllowedOnNode(packet.GetId(), m_gmLevel))
		{
			WLOG("Player " << m_characterData->name << " attempted to use a GM command without sufficient privileges");
			return PacketParseResult::Pass;
		}

		const auto characterId = m_characterData->characterId;
		strongWorld->GetConnection().sendSinglePacket([characterId, &packet](auth::OutgoingPacket &outPacket)
													  {
			outPacket.Start(auth::realm_world_packet::ProxyPacket);
			outPacket
				<< io::write<uint64>(characterId)
				<< io::write<uint16>(packet.GetId())
				<< io::write<uint32>(packet.GetSize());

			if (packet.GetSize() > 0)
			{
				std::vector<uint8> buffer;
				buffer.resize(packet.GetSize());
				packet.getSource()->read(reinterpret_cast<char*>(&buffer[0]), buffer.size());
				outPacket << io::write_range(buffer);
			}
			
			outPacket.Finish(); });

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnChatMessage(game::IncomingPacket &packet)
	{
		ASSERT(HasCharacterGuid());

		uint8 chatType;
		std::string message;
		std::string targetName;

		if (!(packet >> io::read<uint8>(chatType) >> io::read_limited_string<512>(message)))
		{
			return PacketParseResult::Disconnect;
		}

		if (static_cast<ChatType>(chatType) == ChatType::Whisper
			|| static_cast<ChatType>(chatType) == ChatType::Channel)
		{
			if (!(packet >> io::read_container<uint8>(targetName)))
			{
				return PacketParseResult::Disconnect;
			}
		}

		// Never trust the client's text: drop malformed UTF-8 and invisible tricks before the
		// message reaches other players or the database, and ignore messages with nothing left.
		message = SanitizeChatText(message);
		if (message.empty())
		{
			return PacketParseResult::Pass;
		}

		// Chat types owned by a module (guild chat)
		if (m_modules.OnChatMessage(*this, static_cast<ChatType>(chatType), message))
		{
			return PacketParseResult::Pass;
		}

		// Switch chat type
		switch (static_cast<ChatType>(chatType))
		{
		case ChatType::Say:
		case ChatType::Yell:
		case ChatType::Emote:
			// Forward chat command to world node
			if (const auto strongWorld = m_world.lock())
			{
				strongWorld->LocalChatMessage(GetCharacterGuid(), static_cast<ChatType>(chatType), message);
			}
			break;

		case ChatType::Group:
			if (!m_group || !m_group->IsMember(m_characterData->characterId))
			{
				WLOG("Player tried to send group chat message without being in a group!");
				break;
			}
			m_group->BroadcastPacket([this, &message, chatType](game::OutgoingPacket &outPacket)
									 {
					outPacket.Start(game::realm_client_packet::ChatMessage);
					outPacket
						<< io::write_packed_guid(m_characterData->characterId)
						<< io::write<uint8>(chatType)
						<< io::write_range(message)
						<< io::write<uint8>(0)
						<< io::write<uint8>(0);
					outPacket.Finish(); });
			break;

		case ChatType::Whisper:
		{
			if (targetName.empty())
			{
				WLOG("Whisper received with empty target name, ignoring.");
				break;
			}

			if (IsWhisperToSelf(m_characterData->name, targetName))
			{
				SendSystemMessage("You cannot whisper yourself.");
				return PacketParseResult::Pass;
			}

			Player* target = m_manager.GetPlayerByCharacterName(targetName);
			if (target == nullptr)
			{
				// Target not found — send system error back to sender; skip DB log for failed whispers
				const std::string errorMsg = "No player named '" + targetName + "' is currently online.";
				SendPacket([this, &errorMsg](game::OutgoingPacket &outPacket)
				{
					outPacket.Start(game::realm_client_packet::ChatMessage);
					outPacket
						<< io::write_packed_guid(0)
						<< io::write<uint8>(ChatType::System)
						<< io::write_range(errorMsg) << io::write<uint8>(0)
						<< io::write<uint8>(0)
						<< io::write<uint8>(0);
					outPacket.Finish();
				});
				return PacketParseResult::Pass;
			}

			target->SendPacket([this, &message, chatType](game::OutgoingPacket &outPacket)
			{
				outPacket.Start(game::realm_client_packet::ChatMessage);
				outPacket
					<< io::write_packed_guid(m_characterData->characterId)
					<< io::write<uint8>(chatType)
					<< io::write_range(message) << io::write<uint8>(0)
					<< io::write<uint8>(0)
					<< io::write<uint8>(0);
				outPacket.Finish();
			});
		}
		break;

		case ChatType::Raid:
			if (!m_group || !m_group->IsMember(m_characterData->characterId))
			{
				WLOG("Player tried to send raid chat message without being in a group!");
				break;
			}
			m_group->BroadcastPacket([this, &message, chatType](game::OutgoingPacket &outPacket)
									 {
					outPacket.Start(game::realm_client_packet::ChatMessage);
					outPacket
						<< io::write_packed_guid(m_characterData->characterId)
						<< io::write<uint8>(chatType)
						<< io::write_range(message)
						<< io::write<uint8>(0)
						<< io::write<uint8>(0);
					outPacket.Finish(); });
			break;

		case ChatType::Channel:
		{
			// The client sends the global channel id as the target string.
			uint32 channelId = 0;
			try
			{
				channelId = static_cast<uint32>(std::stoul(targetName));
			}
			catch (const std::exception&)
			{
				WLOG("Received channel chat message with invalid channel id '" << targetName << "'");
				break;
			}

			ChatChannel* channel = m_channelMgr.GetChannelById(channelId);
			if (!channel || !channel->IsMember(m_characterData->characterId))
			{
				// Not a member (or channel no longer exists) — silently ignore.
				break;
			}

			// Buffer the message for batched delivery to all online members.
			m_channelMgr.QueueMessage(channelId, m_characterData->characterId, message);
			break;
		}

		default:
			ELOG("Unsupported chat type received from player: " << log_hex_digit(chatType));
			return PacketParseResult::Disconnect;
		}

		// Store in database
		m_database.asyncRequestKeyed(m_characterData->characterId, [](bool) {}, &IDatabase::ChatMessage, m_characterData->characterId, static_cast<uint16>(chatType), message);

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnNameQuery(game::IncomingPacket &packet)
	{
		uint64 guid;
		if (!(packet >> io::read_packed_guid(guid)))
		{
			return PacketParseResult::Disconnect;
		}

		DLOG("Received CMSG_NAME_QUERY for unit " << log_hex_digit(guid) << "...");

		const Player *player = m_manager.GetPlayerByCharacterGuid(guid);
		if (player != nullptr)
		{
			String name = player->GetCharacterName();
			m_connection->sendSinglePacket([guid, &name](game::OutgoingPacket &packet)
										   {
					packet.Start(game::realm_client_packet::NameQueryResult);
					packet
						<< io::write_packed_guid(guid)
						<< io::write<uint8>(true)
						<< io::write_range(name) << io::write<uint8>(0);
					packet.Finish(); });
		}
		else
		{
			// We have to look up the player name in the database
			std::weak_ptr weakThis = shared_from_this();
			auto handler = [weakThis, guid](std::optional<String> &playerName)
			{
				if (const auto strongThis = weakThis.lock())
				{
					strongThis->m_connection->sendSinglePacket([guid, &playerName](game::OutgoingPacket &packet)
															   {
							packet.Start(game::realm_client_packet::NameQueryResult);
							packet
								<< io::write_packed_guid(guid)
								<< io::write<uint8>(playerName ? true : false);
								if (playerName)
								{
									packet
										<< io::write_range(*playerName) << io::write<uint8>(0);
								}
							packet.Finish(); });
				}
			};
			m_database.asyncRequestKeyed(guid, std::move(handler), &IDatabase::GetCharacterNameById, guid);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGuildQuery(game::IncomingPacket &packet)
	{
		uint64 guid;
		if (!(packet >> io::read_packed_guid(guid)))
		{
			return PacketParseResult::Disconnect;
		}

		DLOG("Received CMSG_GUILD_QUERY for unit " << log_hex_digit(guid) << "...");

		Guild *guild = m_guildMgr.GetGuild(guid);
		if (!guild)
		{
			WLOG("Queried guild " << log_hex_digit(guid) << " does not exist!");

			m_connection->sendSinglePacket([guid](game::OutgoingPacket &packet)
										   {
					packet.Start(game::realm_client_packet::GuildQueryResponse);
					packet
						<< io::write_packed_guid(guid)
						<< io::write<uint8>(false);
					packet.Finish(); });
			return PacketParseResult::Pass;
		}

		GuildInfo info;
		info.id = guild->GetId();
		info.name = guild->GetName();

		m_connection->sendSinglePacket([&info](game::OutgoingPacket &packet)
									   {
				packet.Start(game::realm_client_packet::GuildQueryResponse);
				packet
					<< io::write_packed_guid(info.id)
					<< io::write<uint8>(true)
					<< info;
				packet.Finish(); });

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnDbQuery(game::IncomingPacket &packet)
	{
		uint64 guid;
		if (!(packet >> io::read_packed_guid(guid)))
		{
			return PacketParseResult::Disconnect;
		}

		switch (packet.GetId())
		{
		case game::client_realm_packet::CreatureQuery:
			OnQueryCreature(guid);
			break;

		case game::client_realm_packet::ItemQuery:
			OnQueryItem(guid);
			break;

		case game::client_realm_packet::QuestQuery:
			OnQueryQuest(guid);
			break;

		case game::client_realm_packet::ObjectQuery:
			OnQueryObject(guid);
			break;

		default:
			ELOG("Player tried to query unsupported item, packet handler might be subscribed for wrong op code (" << packet.GetId() << ")");
			break;
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnSetActionBarButton(game::IncomingPacket &packet)
	{
		uint8 slot;
		if (!(packet >> io::read<uint8>(slot)))
		{
			return PacketParseResult::Disconnect;
		}

		if (slot >= MaxActionButtons)
		{
			ELOG("Wrong action bar button slot");
			return PacketParseResult::Disconnect;
		}

		if (!(packet >> m_actionButtons[slot]))
		{
			return PacketParseResult::Disconnect;
		}

		// State is now changed
		m_actionButtons[slot].state = action_button_update_state::Changed;
		m_pendingButtons = true;

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnMoveWorldPortAck(game::IncomingPacket &packet)
	{
		DLOG("Received MoveWorldPortAck from player " << log_hex_digit(m_characterData->characterId));

		ASSERT(!m_newWorldAckHandler.IsEmpty());
		m_newWorldAckHandler.Clear();

		if (!IsDungeonMap(m_transferMap))
		{
			m_manager.GetDungeonEntrances().Remove(m_characterData->characterId);
		}
		else if (!IsDungeonMap(m_characterData->mapId))
		{
			m_manager.GetDungeonEntrances().Set(m_characterData->characterId, StepOutOfTriggers(m_project.areaTriggers,
				{ m_characterData->mapId, m_characterData->position, m_characterData->facing.GetValueRadians() }));
		}

		m_characterData->mapId = m_transferMap;
		m_characterData->position = m_transferPosition;
		m_characterData->facing = m_transferFacing;

		std::optional<InstanceId> overrideInstance = ConsumeInstanceOverride(m_pendingInstanceOverride, m_transferMap);
		if (!overrideInstance && m_ghostTargetGuid != 0)
		{
			// A ghosting GM entering the target's map joins the target's instance, whatever way they got there.
			if (Player* target = m_manager.GetPlayerByCharacterGuid(m_ghostTargetGuid); target && target->HasCharacterGuid())
			{
				overrideInstance = GhostInstanceFor(target->GetCharacterData().mapId, target->GetWorldInstanceId(), m_transferMap);
			}
		}

		m_wasJoinRefused = false;
		EnterMap(false, overrideInstance);

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGroupInvite(game::IncomingPacket &packet)
	{
		String playerName;
		if (!(packet >> io::read_container<uint8>(playerName)))
		{
			return PacketParseResult::Disconnect;
		}

		// Try to find that player
		auto player = m_manager.GetPlayerByCharacterName(playerName);
		if (!player)
		{
			WLOG("Unable to invite player: Player " << playerName << " not found (may be offline)");
			SendPartyOperationResult(party_operation::Invite, party_result::CantFindTarget, playerName);
			return PacketParseResult::Pass;
		}

		if (player == this)
		{
			WLOG("Player wants to invite himself");
			SendPartyOperationResult(party_operation::Invite, party_result::CantInviteYourself, playerName);
			return PacketParseResult::Pass;
		}

		if (player->GetGroup() != nullptr)
		{
			WLOG("Unable to invite player: Player " << playerName << " is already a member of a group");
			SendPartyOperationResult(party_operation::Invite, party_result::AlreadyInGroup, playerName);
			return PacketParseResult::Pass;
		}

		// Are we already in a group?
		if (!m_group)
		{
			// Not yet in a group - create a new one!
			m_group = std::make_shared<PlayerGroup>(m_groupIdGenerator.GenerateId(), m_manager, AsyncGroupDatabase{
					// Adapts the full-interface dispatcher to the narrow one. IDatabase derives
					// from IGroupDatabase, so this is a static upcast on the pool thread.
					[worker = m_database.GetAsyncWorker()](uint64 key, std::function<void(IGroupDatabase&)> work)
					{
						worker(key, [work = std::move(work)](IDatabase& database) { work(database); });
					},
					m_database.GetResultDispatcher() }, m_timerQueue, m_shardService);
			m_group->Create(m_characterData->characterId, m_characterData->name);
			if (const auto world = GetOwningWorld())
			{
				NotifyWorldOfGroup(*world);
			}
		}
		else if (!m_group->IsLeaderOrAssistant(m_characterData->characterId))
		{
			WLOG("Unable to invite player: Player has no right to invite other players");
			SendPartyOperationResult(party_operation::Invite, party_result::YouNotLeader, playerName);
			return PacketParseResult::Pass;
		}

		const auto result = m_group->AddInvite(player->GetCharacterGuid());
		if (result != party_result::Ok)
		{
			SendPartyOperationResult(party_operation::Invite, result, playerName);
			return PacketParseResult::Pass;
		}

		player->SetGroup(m_group);
		player->SetInviterGuid(m_characterData->characterId);
		player->SendPartyInvite(m_characterData->name);

		SendPartyOperationResult(party_operation::Invite, party_result::Ok, playerName);
		m_group->SendUpdate();

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGroupUninvite(game::IncomingPacket &packet)
	{
		String playerName;
		if (!(packet >> io::read_container<uint8>(playerName)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!m_group)
		{
			WLOG("Player tried to uninvite player from group without being in a group");
			SendPartyOperationResult(party_operation::Leave, party_result::YouNotInGroup, playerName);
			return PacketParseResult::Pass;
		}

		ASSERT(m_characterData);
		if (!m_group->IsLeaderOrAssistant(m_characterData->characterId))
		{
			WLOG("Player tried to uninvite player from group without being the leader or assistant");
			SendPartyOperationResult(party_operation::Leave, party_result::YouNotLeader, playerName);
			return PacketParseResult::Pass;
		}

		const uint64 guid = m_group->GetMemberGuid(playerName);
		if (guid == 0)
		{
			WLOG("Player tried to uninvite player " << playerName << " from group who is not in the group");
			SendPartyOperationResult(party_operation::Leave, party_result::NotInYourParty, playerName);
			return PacketParseResult::Pass;
		}

		// Assistants may not kick the leader
		if (m_group->GetLeader() != m_characterData->characterId &&
			m_group->GetLeader() == guid)
		{
			WLOG("Player tried to uninvite player " << playerName << " from group who is the leader");
			SendPartyOperationResult(party_operation::Leave, party_result::YouNotLeader, playerName);
			return PacketParseResult::Pass;
		}

		DLOG("Player wants to kick player " << playerName << " from group");
		m_group->RemoveMember(guid);

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGroupAccept(game::IncomingPacket &packet)
	{
		if (!m_group || m_inviterGuid == 0)
		{
			ELOG("Player tried to accept group invite with no pending group invite");
			return PacketParseResult::Disconnect;
		}

		DLOG("Player accepted group invite");

		auto result = m_group->AddMember(m_characterData->characterId, m_characterData->name);
		if (result != party_result::Ok)
		{
			ELOG("Failed to add player to group: " << result);
			DeclineGroupInvite();
			return PacketParseResult::Pass;
		}

		m_inviterGuid = 0;

		// In the middle of a map change nobody has the character. The next node gets the group with it.
		if (const auto world = GetOwningWorld())
		{
			NotifyWorldOfGroup(*world);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGroupDecline(game::IncomingPacket &packet)
	{
		DeclineGroupInvite();

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGroupLeave(game::IncomingPacket& packet)
	{
		if (!m_group)
		{
			SendPartyOperationResult(party_operation::Leave, party_result::YouNotInGroup, "");
			WLOG("Player tried to leave group without being in a group");
			return PacketParseResult::Pass;
		}

		DLOG("Player wants to leave group");
		m_group->RemoveMember(m_characterData->characterId);
		m_group.reset();
		
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGroupDisband(game::IncomingPacket& packet)
	{
		if (!m_group)
		{
			SendPartyOperationResult(party_operation::Disband, party_result::YouNotInGroup, "");
			WLOG("Player tried to disband group without being in a group");
			return PacketParseResult::Pass;
		}

		if (m_group->GetLeader() != m_characterData->characterId)
		{
			SendPartyOperationResult(party_operation::Disband, party_result::YouNotLeader, "");
			WLOG("Player tried to disband group without being the leader");
			return PacketParseResult::Pass;
		}

		m_group->Disband(false);

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnPartyPing(game::IncomingPacket& packet)
	{
		uint8 pingType = 0;
		if (!(packet >> io::read<uint8>(pingType)))
		{
			return PacketParseResult::Disconnect;
		}

		const uint64 senderGuid = m_characterData->characterId;

		if (pingType == 0)
		{
			// Position ping
			float x = 0.0f, y = 0.0f, z = 0.0f;
			if (!(packet >> io::read<float>(x) >> io::read<float>(y) >> io::read<float>(z)))
			{
				return PacketParseResult::Disconnect;
			}

			auto broadcast = [senderGuid, x, y, z](game::OutgoingPacket& outPacket)
			{
				outPacket.Start(game::realm_client_packet::PartyPing);
				outPacket << io::write_packed_guid(senderGuid)
						  << io::write<uint8>(0)
						  << io::write<float>(x)
						  << io::write<float>(y)
						  << io::write<float>(z);
				outPacket.Finish();
			};

			if (m_group) { m_group->BroadcastPacket(broadcast); }
			else { GetConnection().sendSinglePacket(broadcast); }
		}
		else
		{
			// Unit ping
			uint64 targetGuid = 0;
			if (!(packet >> io::read_packed_guid(targetGuid)))
			{
				return PacketParseResult::Disconnect;
			}

			auto broadcast = [senderGuid, targetGuid](game::OutgoingPacket& outPacket)
			{
				outPacket.Start(game::realm_client_packet::PartyPing);
				outPacket << io::write_packed_guid(senderGuid)
						  << io::write<uint8>(1)
						  << io::write_packed_guid(targetGuid);
				outPacket.Finish();
			};

			if (m_group) { m_group->BroadcastPacket(broadcast); }
			else { GetConnection().sendSinglePacket(broadcast); }
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnSetLootMethod(game::IncomingPacket& packet)
	{
		uint8 method = 0;
		uint64 lootMasterGuid = 0;
		uint8 lootThreshold = 2;
		if (!(packet >> io::read<uint8>(method) >> io::read<uint64>(lootMasterGuid) >> io::read<uint8>(lootThreshold)))
		{
			return PacketParseResult::Disconnect;
		}

		// Only the group leader may change loot method
		if (!m_group || m_group->GetLeader() != m_characterData->characterId)
		{
			return PacketParseResult::Pass;
		}

		if (method > loot_method::GroupLoot || lootThreshold > item_quality::Legendary)
		{
			WLOG("Player " << log_hex_digit(m_characterData->characterId) << " sent an invalid loot method " << static_cast<uint32>(method) << " / threshold " << static_cast<uint32>(lootThreshold));
			return PacketParseResult::Pass;
		}

		const auto lootMethod = static_cast<LootMethod>(method);

		// MasterLoot sentinel: GUID 0 means "leader self-assigns as loot master" (client sends 0 by design).
		// A loot master who is not in the group could never hand anything out, so the leader takes over.
		if (lootMethod == loot_method::MasterLoot && (lootMasterGuid == 0 || !m_group->IsMember(lootMasterGuid)))
		{
			lootMasterGuid = m_characterData->characterId;
		}
		else if (lootMethod != loot_method::MasterLoot)
		{
			lootMasterGuid = 0;
		}

		m_group->SetLootMethod(lootMethod, lootMasterGuid, lootThreshold);

		// CRITICAL: SendUpdate() must be called so all clients receive the updated GroupList packet
		m_group->SendUpdate();

		// Sync loot method to world server for every group member so creature_ai_death_state can read it
		for (const auto& [memberGuid, memberSlot] : m_group->GetMembers())
		{
			if (const auto memberPlayer = m_manager.GetPlayerByCharacterGuid(memberGuid))
			{
				if (const auto world = memberPlayer->GetOwningWorld())
				{
					world->NotifyPlayerGroupLootMethodChanged(memberGuid, method, lootMasterGuid, lootThreshold);
				}
			}
		}

		return PacketParseResult::Pass;
	}

	String Player::GetMapName(const MapId mapId) const
	{
		const proto::MapEntry* mapEntry = m_project.maps.getById(mapId);
		return mapEntry ? mapEntry->name() : String();
	}

	PacketParseResult Player::OnResetInstances(game::IncomingPacket& packet)
	{
		if (!m_characterData)
		{
			ELOG("Player tried to reset instances without having character data");
			return PacketParseResult::Disconnect;
		}

		const bool inGroup = m_group && m_group->IsCreated();
		const bool isGroupLeader = !inGroup || m_group->GetLeader() == m_characterData->characterId;

		// A character standing on a non-global map is inside the very instance it would release.
		bool requesterInsideInstance = false;
		if (!m_instanceId.is_nil())
		{
			const proto::MapEntry* currentMap = m_project.maps.getById(m_characterData->mapId);
			requesterInsideInstance = currentMap && currentMap->instancetype() != proto::MapEntry_MapInstanceType_GLOBAL;
		}

		// A group shares one set of bindings; a character outside of a group has its own.
		const std::map<MapId, InstanceId> bindings = inGroup ? m_group->GetInstanceBindings() : m_dungeonBindings.GetAll();

		const InstanceResetPlan plan = PlanInstanceReset(bindings, requesterInsideInstance, isGroupLeader,
			[this](const InstanceId instanceId)
			{
				std::vector<uint64> occupants;
				m_manager.ForEachPlayer([&instanceId, &occupants](Player& player)
					{
						if (player.HasCharacterGuid() && player.GetWorldInstanceId() == instanceId)
						{
							occupants.push_back(player.GetCharacterGuid());
						}
					});

				return occupants;
			});

		switch (plan.rejection)
		{
		case instance_reset_rejection::NotGroupLeader:
			SendInstanceResetResult(game::instance_reset_result::NotGroupLeader, String());
			return PacketParseResult::Pass;
		case instance_reset_rejection::InsideInstance:
			SendInstanceResetResult(game::instance_reset_result::PlayersInside, GetMapName(m_characterData->mapId));
			return PacketParseResult::Pass;
		case instance_reset_rejection::NothingBound:
			SendInstanceResetResult(game::instance_reset_result::NothingToReset, String());
			return PacketParseResult::Pass;
		default:
			break;
		}

		for (const auto& entry : plan.blocked)
		{
			const String mapName = GetMapName(entry.mapId);

			// The leader is told why nothing happened, everyone still inside is told to leave.
			SendInstanceResetResult(game::instance_reset_result::PlayersInside, mapName);

			for (const uint64 occupantGuid : entry.occupants)
			{
				if (Player* occupant = m_manager.GetPlayerByCharacterGuid(occupantGuid))
				{
					occupant->SendInstanceResetResult(game::instance_reset_result::BlockedByYou, mapName);
				}
			}
		}

		for (const auto& entry : plan.reset)
		{
			const String mapName = GetMapName(entry.mapId);

			// Everyone bound to the instance has to learn about it before the bindings go away.
			m_manager.ForEachPlayer([&entry, &mapName](Player& player)
				{
					if (player.HasCharacterGuid() && player.IsBoundToInstance(entry.instanceId))
					{
						player.SendInstanceResetResult(game::instance_reset_result::Success, mapName);
					}
				});

			// Ask the hosting node to drop the instance. It is empty, so this only frees it
			// earlier than the node's own idle timeout would; the binding is what actually makes
			// the next entry create a fresh instance.
			if (const std::shared_ptr<World> world = m_worldManager.GetWorldByInstanceId(entry.instanceId))
			{
				world->RequestInstanceReset(entry.instanceId);
			}

			m_manager.OnInstanceDestroyed(entry.instanceId);

			ILOG("Character " << m_characterData->name << " reset instance " << entry.instanceId << " of map " << entry.mapId);
		}

		return PacketParseResult::Pass;
	}

	bool Player::IsBoundToInstance(const InstanceId& instanceId) const
	{
		if (m_group && m_group->IsCreated())
		{
			for (const auto& [mapId, boundInstance] : m_group->GetInstanceBindings())
			{
				if (boundInstance == instanceId)
				{
					return true;
				}
			}
		}

		for (const auto& [mapId, boundInstance] : m_dungeonBindings.GetAll())
		{
			if (boundInstance == instanceId)
			{
				return true;
			}
		}

		return false;
	}

	void Player::SendInstanceResetResult(const uint8 result, const String& mapName)
	{
		SendPacket([result, &mapName](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::InstanceResetResult);
				packet
					<< io::write<uint8>(result)
					<< io::write_dynamic_range<uint8>(mapName);
				packet.Finish();
			});
	}

	PacketParseResult Player::OnLogoutRequest(game::IncomingPacket &packet)
	{
		if (!m_characterData)
		{
			// It was thrown out of the world in the same moment.
			WLOG("Player tried to logout without having character data");
			return PacketParseResult::Pass;
		}

		DLOG("Player wants to log out");

		// TODO: In the future we should check if the player can logout (is in combat etc.) and implement a logout timer
		// but for simplicity we enable instant logout everywhere for now
		switch (m_entry.OnLogoutRequested())
		{
		case WorldEntry::LogoutAction::OrderLeave:
			// If the node was lost, the player hears of that instead.
			if (const auto world = GetOwningWorld())
			{
				world->Leave(m_characterData->characterId, auth::world_left_reason::Logout);
			}
			break;

		case WorldEntry::LogoutAction::Finish:
			FinishLogout();
			break;

		case WorldEntry::LogoutAction::Wait:
			break;
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnNodeConnectionLost(game::IncomingPacket& packet)
	{
		uint64 ticketId = 0;
		if (!(packet >> io::read<uint64>(ticketId)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!m_characterData || !m_entry.OnClientLostNode(ticketId))
		{
			return PacketParseResult::Pass;
		}

		WLOG("The client of character " << log_hex_digit(m_characterData->characterId) << " has no connection to its world node");
		if (const auto world = GetOwningWorld())
		{
			world->Leave(m_characterData->characterId, auth::world_left_reason::ConnectionLost);
		}
		return PacketParseResult::Pass;
	}

	// Chat channel implementations

	void Player::LoadAndJoinChatChannels()
	{
		if (!m_characterData)
		{
			return;
		}

		const uint64 characterId = m_characterData->characterId;
		std::weak_ptr weakThis = shared_from_this();
		auto handler = [weakThis, characterId](const std::optional<std::vector<CharacterChannelState>>& states)
		{
			const auto strongThis = weakThis.lock();
			if (!strongThis)
			{
				return;
			}

			const std::vector<CharacterChannelState> resolved = states.value_or(std::vector<CharacterChannelState>{});
			const std::vector<uint32> effective = strongThis->m_channelMgr.GetEffectiveChannels(resolved);

			// Register into each channel without persisting (these memberships already reflect
			// the persisted state) and without per-channel notifications - the client gets the
			// complete list below in a single packet.
			for (const uint32 channelId : effective)
			{
				if (strongThis->m_channelMgr.GetChannelById(channelId) != nullptr)
				{
					strongThis->m_chatChannels.insert(channelId);
					strongThis->m_channelMgr.RegisterMember(channelId, characterId);
				}
			}

			strongThis->SendChannelList();
		};

		m_database.asyncRequestKeyed(characterId, std::move(handler), &IDatabase::LoadCharacterChannelStates, characterId);
	}

	void Player::SendChannelList()
	{
		SendPacket([this](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::ChannelList);
			packet << io::write<uint8>(static_cast<uint8>(m_chatChannels.size()));
			for (const uint32 channelId : m_chatChannels)
			{
				ChatChannel* channel = m_channelMgr.GetChannelById(channelId);
				const String name = channel ? channel->GetName() : String();
				const uint32 flags = channel ? channel->GetFlags() : 0;
				packet
					<< io::write<uint32>(channelId)
					<< io::write_dynamic_range<uint8>(name)
					<< io::write<uint32>(flags);
			}
			packet.Finish();
		});
	}

	void Player::JoinChatChannel(ChatChannel& channel, bool persist)
	{
		if (!m_characterData)
		{
			return;
		}

		const uint32 channelId = channel.GetId();
		m_chatChannels.insert(channelId);
		m_channelMgr.RegisterMember(channelId, m_characterData->characterId);

		if (persist)
		{
			m_database.asyncRequestKeyed(m_characterData->characterId, [](bool) {}, &IDatabase::SetCharacterChannelState, m_characterData->characterId, channelId, static_cast<uint8>(1));
		}

		const String name = channel.GetName();
		SendPacket([channelId, name](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::ChannelNotify);
			packet
				<< io::write<uint8>(game::channel_notify::Joined)
				<< io::write<uint32>(channelId)
				<< io::write_dynamic_range<uint8>(name);
			packet.Finish();
		});
	}

	void Player::LeaveChatChannel(ChatChannel& channel, bool persist)
	{
		if (!m_characterData)
		{
			return;
		}

		const uint32 channelId = channel.GetId();
		m_chatChannels.erase(channelId);
		m_channelMgr.UnregisterMember(channelId, m_characterData->characterId);

		if (persist)
		{
			m_database.asyncRequestKeyed(m_characterData->characterId, [](bool) {}, &IDatabase::SetCharacterChannelState, m_characterData->characterId, channelId, static_cast<uint8>(0));
		}

		const String name = channel.GetName();
		SendPacket([channelId, name](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::ChannelNotify);
			packet
				<< io::write<uint8>(game::channel_notify::Left)
				<< io::write<uint32>(channelId)
				<< io::write_dynamic_range<uint8>(name);
			packet.Finish();
		});
	}

	void Player::LeaveAllChatChannels()
	{
		if (!m_characterData)
		{
			m_chatChannels.clear();
			return;
		}

		for (const uint32 channelId : m_chatChannels)
		{
			m_channelMgr.UnregisterMember(channelId, m_characterData->characterId);
		}
		m_chatChannels.clear();
	}

	PacketParseResult Player::OnChannelJoin(game::IncomingPacket& packet)
	{
		String channelName;
		if (!(packet >> io::read_container<uint8>(channelName)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!m_characterData)
		{
			return PacketParseResult::Pass;
		}

		ChatChannel* channel = m_channelMgr.GetChannelByName(channelName);
		if (!channel)
		{
			// No such well-known channel — tell the client the join failed.
			SendPacket([channelName](game::OutgoingPacket& outPacket)
			{
				outPacket.Start(game::realm_client_packet::ChannelNotify);
				outPacket
					<< io::write<uint8>(game::channel_notify::DoesNotExist)
					<< io::write<uint32>(0)
					<< io::write_dynamic_range<uint8>(channelName);
				outPacket.Finish();
			});
			return PacketParseResult::Pass;
		}

		if (m_chatChannels.find(channel->GetId()) != m_chatChannels.end())
		{
			const String name = channel->GetName();
			const uint32 channelId = channel->GetId();
			SendPacket([channelId, name](game::OutgoingPacket& outPacket)
			{
				outPacket.Start(game::realm_client_packet::ChannelNotify);
				outPacket
					<< io::write<uint8>(game::channel_notify::AlreadyMember)
					<< io::write<uint32>(channelId)
					<< io::write_dynamic_range<uint8>(name);
				outPacket.Finish();
			});
			return PacketParseResult::Pass;
		}

		JoinChatChannel(*channel, true);
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnChannelLeave(game::IncomingPacket& packet)
	{
		uint32 channelId = 0;
		if (!(packet >> io::read<uint32>(channelId)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!m_characterData)
		{
			return PacketParseResult::Pass;
		}

		if (m_chatChannels.find(channelId) == m_chatChannels.end())
		{
			// Not a member — nothing to do.
			return PacketParseResult::Pass;
		}

		ChatChannel* channel = m_channelMgr.GetChannelById(channelId);
		if (!channel)
		{
			// Channel no longer exists in game data but the player still had it: drop the
			// stale membership and persist the leave so it doesn't reappear.
			m_chatChannels.erase(channelId);
			m_database.asyncRequestKeyed(m_characterData->characterId, [](bool) {}, &IDatabase::SetCharacterChannelState, m_characterData->characterId, channelId, static_cast<uint8>(0));
			return PacketParseResult::Pass;
		}

		LeaveChatChannel(*channel, true);
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnMailListRequest(game::IncomingPacket &packet)
	{
		std::weak_ptr weakThis{ shared_from_this() };
		auto handler = [weakThis](std::optional<std::vector<MailInfo>> result)
		{
			if (auto strongThis = weakThis.lock())
			{
				strongThis->SendMailList(result.value_or(std::vector<MailInfo>{}));
			}
		};

		m_database.asyncRequestKeyed(GetCharacterGuid(), std::move(handler), &IDatabase::GetMailList, GetCharacterGuid());
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnMailDelete(game::IncomingPacket &packet)
	{
		uint64 mailId;
		if (!(packet >> io::read<uint64>(mailId)))
		{
			return PacketParseResult::Disconnect;
		}

		std::weak_ptr weakThis{ shared_from_this() };
		auto handler = [weakThis](bool)
		{
			// Refresh the client's mail list regardless of the outcome so it stays in sync
			if (const auto strongThis = weakThis.lock())
			{
				auto listHandler = [weakThis](std::optional<std::vector<MailInfo>> result)
				{
					if (auto strongInner = weakThis.lock())
					{
						strongInner->SendMailList(result.value_or(std::vector<MailInfo>{}));
					}
				};

				strongThis->m_database.asyncRequestKeyed(strongThis->GetCharacterGuid(), std::move(listHandler), &IDatabase::GetMailList, strongThis->GetCharacterGuid());
			}
		};

		m_database.asyncRequestKeyed(GetCharacterGuid(), std::move(handler), &IDatabase::DeleteMail, GetCharacterGuid(), mailId);
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnMailMarkRead(game::IncomingPacket &packet)
	{
		uint64 mailId;
		if (!(packet >> io::read<uint64>(mailId)))
		{
			return PacketParseResult::Disconnect;
		}

		m_database.asyncRequestKeyed(GetCharacterGuid(), [](bool) {}, &IDatabase::MarkMailRead, GetCharacterGuid(), mailId);
		return PacketParseResult::Pass;
	}

	void Player::SendMailList(std::vector<MailInfo> mails)
	{
		SendPacket([&mails](game::OutgoingPacket &packet)
		{
			packet.Start(game::realm_client_packet::MailList);
			packet << io::write<uint16>(mails.size());
			for (const auto &mail : mails)
			{
				packet << mail;
			}
			packet.Finish();
		});
	}

	void Player::SendMailNotify()
	{
		std::weak_ptr weakThis{ shared_from_this() };
		auto handler = [weakThis](std::optional<uint32> unreadCount)
		{
			if (auto strongThis = weakThis.lock())
			{
				const uint32 count = unreadCount.value_or(0);
				strongThis->SendPacket([count](game::OutgoingPacket &packet)
				{
					packet.Start(game::realm_client_packet::MailNotify);
					packet << io::write<uint32>(count);
					packet.Finish();
				});
			}
		};

		m_database.asyncRequestKeyed(GetCharacterGuid(), std::move(handler), &IDatabase::GetUnreadMailCount, GetCharacterGuid());
	}

	void Player::TeleportIntoPlayerInstance(const String &targetName)
	{
		Player *player = m_manager.GetPlayerByCharacterName(targetName);
		if (!player || !player->HasCharacterGuid())
		{
			return;
		}

		const String playerName = targetName;

		// The player is connected, so ask its world node for its current location first
		std::weak_ptr weakThis{shared_from_this()};
		player->FetchCharacterLocationAsync([weakThis, playerName](bool succeeded, uint32 mapId, Vector3 position, Radian facing)
											{
				auto strongThis = weakThis.lock();
				if (!strongThis)
				{
					return;
				}

				if (!succeeded)
				{
					ELOG("Failed to fetch player position from world node, world node reported an error");
					return;
				}

				// The GM may have logged out while the location was fetched: without a world node the
				// teleport is dropped, so no override may be set for it either.
				if (!strongThis->GetOwningWorld())
				{
					WLOG("Dropping teleport to player '" << playerName << "': not connected to a world node");
					return;
				}

				// Follow the target into its instance, even across copies of the same dungeon map. The
				// target may have changed maps since its location was fetched; its instance id is only
				// valid for the fetched map, so it is used only while both still agree.
				InstanceId targetInstance{};
				if (Player* target = strongThis->m_manager.GetPlayerByCharacterName(playerName))
				{
					if (target->HasCharacterGuid() && target->GetCharacterData().mapId == mapId)
					{
						targetInstance = target->GetWorldInstanceId();
					}
				}

				strongThis->TeleportIntoInstance(mapId, position, facing, targetInstance); });
	}

	void Player::TeleportIntoInstance(const uint32 mapId, const Vector3& position, const Radian& facing, const InstanceId& instanceId)
	{
		// Without a world node the teleport is dropped, so no override may be set for it either.
		if (!GetOwningWorld())
		{
			WLOG("Dropping teleport to map " << mapId << ": not connected to a world node");
			return;
		}

		// Only when a transfer will actually happen: an in-place teleport inside our own instance
		// never reaches OnMoveWorldPortAck, so an override set for it would linger and redirect a later transfer.
		if (!instanceId.is_nil() && instanceId != m_instanceId)
		{
			m_pendingInstanceOverride = InstanceOverride{ static_cast<MapId>(mapId), instanceId };
		}

		DLOG("Teleporting player to map " << mapId << ", instance " << instanceId << ", location " << position << "...");
		SendTeleportRequest(mapId, position, facing, instanceId);
	}

	void Player::EndGhostLinksToMe()
	{
		if (!m_characterData)
		{
			return;
		}

		const uint64 myGuid = m_characterData->characterId;
		const String myName = m_characterData->name;
		m_manager.ForEachPlayer([this, myGuid, &myName](Player &ghost)
		{
			if (&ghost == this || ghost.m_ghostTargetGuid != myGuid)
			{
				return;
			}

			ghost.m_ghostTargetGuid = 0;
			ghost.SendSystemMessage(myName + " logged out. You are no longer ghosting them.");
		});
	}

	void Player::PullGhostsAlong()
	{
		if (!m_characterData || m_instanceId.is_nil())
		{
			return;
		}

		const uint64 myGuid = m_characterData->characterId;
		const String myName = m_characterData->name;
		const InstanceId myInstance = m_instanceId;

		// Collect first: the teleport looks players up by name, which takes the manager's lock again.
		std::vector<Player*> ghosts;
		m_manager.ForEachPlayer([this, myGuid, &myInstance, &ghosts](Player &ghost)
		{
			// Already there (ghosting each other, or followed in by hand): nothing to do.
			if (&ghost != this && ghost.m_ghostTargetGuid == myGuid && ghost.HasCharacterGuid() && ghost.m_instanceId != myInstance)
			{
				ghosts.push_back(&ghost);
			}
		});

		for (Player *ghost : ghosts)
		{
			ghost->TeleportIntoPlayerInstance(myName);
		}
	}

#ifdef MMO_WITH_DEV_COMMANDS
	PacketParseResult Player::OnCheatGhost(game::IncomingPacket &packet)
	{
		if (!HasGMLevel(gm_level::Gm))
		{
			WLOG("Player " << m_characterData->name << " attempted to use ghost command without sufficient privileges");
			return PacketParseResult::Pass;
		}

		String playerName;
		if (!(packet >> io::read_container<uint8>(playerName)))
		{
			return PacketParseResult::Disconnect;
		}

		// No name: cancel the current ghost link.
		if (playerName.empty())
		{
			if (m_ghostTargetGuid == 0)
			{
				SendSystemMessage("You are not ghosting anyone.");
				return PacketParseResult::Pass;
			}

			const Player *target = m_manager.GetPlayerByCharacterGuid(m_ghostTargetGuid);
			const String targetName = (target && target->HasCharacterGuid()) ? target->GetCharacterData().name : String("your target");
			m_ghostTargetGuid = 0;
			SendSystemMessage("You are no longer ghosting " + targetName + ".");
			return PacketParseResult::Pass;
		}

		Player *target = m_manager.GetPlayerByCharacterName(playerName);
		if (!target || !target->HasCharacterGuid())
		{
			SendSystemMessage("No player named " + playerName + " is online.");
			return PacketParseResult::Pass;
		}

		if (target == this)
		{
			SendSystemMessage("You cannot ghost yourself.");
			return PacketParseResult::Pass;
		}

		m_ghostTargetGuid = target->GetCharacterGuid();
		SendSystemMessage("You are now ghosting " + target->GetCharacterData().name + ". You follow them into every instance they enter until one of you logs out or you type 'ghost'.");

		// Join them right away, unless we already share their instance.
		if (target->GetWorldInstanceId() != m_instanceId)
		{
			TeleportIntoPlayerInstance(target->GetCharacterData().name);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnCheatTeleportToPlayer(game::IncomingPacket &packet)
	{
		// Require GM level 1 for teleport commands
		if (!HasGMLevel(gm_level::Gm))
		{
			WLOG("Player " << m_characterData->name << " attempted to use teleport command without sufficient privileges");
			return PacketParseResult::Pass;
		}

		String playerName;
		if (!(packet >> io::read_container<uint8>(playerName)))
		{
			return PacketParseResult::Disconnect;
		}

		// Resolve player by name
		Player *player = m_manager.GetPlayerByCharacterName(playerName);
		if (!player)
		{
			// We could not find a player currently online with the given name, so we ask the database and teleport to the location the character logged out
			std::weak_ptr weakThis{shared_from_this()};
			auto handler = [weakThis, playerName](const std::optional<CharacterLocationData> &result)
			{
				if (auto strongThis = weakThis.lock())
				{
					if (!result)
					{
						WLOG("Failed to teleport to player because no character named '" << playerName << "' exists!");
						return;
					}

					strongThis->SendTeleportRequest(result->map, result->position, result->facing);
				}
			};

			// Execute
			m_database.asyncRequest(std::move(handler), &IDatabase::GetCharacterLocationDataByName, playerName);
			return PacketParseResult::Pass;
		}

		// Player is currently connected: follow it into its instance
		TeleportIntoPlayerInstance(playerName);

		return PacketParseResult::Pass;
	}
#endif

#ifdef MMO_WITH_DEV_COMMANDS
	PacketParseResult Player::OnCheatSetSubsystem(game::IncomingPacket &packet)
	{
		uint8 subsystem = 0;
		uint8 enabled = 0;
		if (!(packet >> io::read<uint8>(subsystem) >> io::read<uint8>(enabled)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!HasGMLevel(gm_level::Gm))
		{
			WLOG("Player " << m_characterData->name << " attempted to toggle a subsystem without sufficient privileges");
			return PacketParseResult::Pass;
		}

		if (!GetWorldManager().SetSubsystemEnabled(static_cast<game::Subsystem>(subsystem), enabled != 0, GetManager()))
		{
			WLOG("Player " << m_characterData->name << " tried to toggle unknown subsystem " << static_cast<uint32>(subsystem));
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnCheatSetTimeOfDay(game::IncomingPacket &packet)
	{
		uint8 reset = 0;
		uint32 timeOfDay = 0;
		uint32 transitionMs = 0;
		if (!(packet >> io::read<uint8>(reset) >> io::read<uint32>(timeOfDay) >> io::read<uint32>(transitionMs)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!HasGMLevel(gm_level::Gm))
		{
			WLOG("Player " << m_characterData->name << " attempted to set the time of day without sufficient privileges");
			return PacketParseResult::Pass;
		}

		if (reset != 0)
		{
			ILOG("Player " << m_characterData->name << " reset the time of day to the system time");
			m_timeOfDayManager.Reset(transitionMs);
			return PacketParseResult::Pass;
		}

		if (timeOfDay >= constants::OneDay)
		{
			WLOG("Player " << m_characterData->name << " sent an invalid time of day " << timeOfDay);
			return PacketParseResult::Pass;
		}

		ILOG("Player " << m_characterData->name << " set the time of day to " << FormatTimeOfDay(timeOfDay));
		m_timeOfDayManager.SetTimeOfDay(timeOfDay, transitionMs);
		return PacketParseResult::Pass;
	}
#endif

	void Player::SendSystemMessage(const String &message)
	{
		m_connection->sendSinglePacket([&message](game::OutgoingPacket &outPacket)
		{
			outPacket.Start(game::realm_client_packet::ChatMessage);
			outPacket
				<< io::write_packed_guid(0)
				<< io::write<uint8>(ChatType::System)
				<< io::write_range(message) << io::write<uint8>(0)
				<< io::write<uint8>(0)
				<< io::write<uint8>(0);
			outPacket.Finish();
		});
	}

	void Player::SendGmFlagStatus()
	{
		if (!m_characterData || m_characterData->gmFlags == gm_flags::None)
		{
			return;
		}

		if (m_characterData->gmFlags & gm_flags::Invisible)
		{
			SendSystemMessage("GM invisibility is on.");
		}
		if (m_characterData->gmFlags & gm_flags::Godmode)
		{
			SendSystemMessage("Godmode is on.");
		}
	}

#ifdef MMO_WITH_DEV_COMMANDS
	PacketParseResult Player::OnCheatGmFlag(game::IncomingPacket &packet)
	{
		const bool isInvisible = packet.GetId() == game::client_realm_packet::CheatInvisible;
		const uint8 flag = isInvisible ? gm_flags::Invisible : gm_flags::Godmode;

		if (!HasGMLevel(isInvisible ? gm_level::Gm : gm_level::SeniorGm))
		{
			WLOG("Player " << m_characterData->name << " attempted to use a GM command without sufficient privileges");
			return PacketParseResult::Pass;
		}

		uint8 enable = 0;
		if (!(packet >> io::read<uint8>(enable)))
		{
			return PacketParseResult::Disconnect;
		}

		if (enable)
		{
			m_characterData->gmFlags |= flag;
		}
		else
		{
			m_characterData->gmFlags &= ~flag;
		}

		m_database.asyncRequestKeyed(m_characterData->characterId, [](bool) {}, &IDatabase::SetCharacterGmFlags, m_characterData->characterId, m_characterData->gmFlags);

		SendSystemMessage(std::string(isInvisible ? "GM invisibility" : "Godmode") + (enable ? " is on." : " is off."));
		ForwardGmFlagsToWorld();
		return PacketParseResult::Pass;
	}

	void Player::ForwardGmFlagsToWorld()
	{
		if (const auto world = GetOwningWorld(); world && m_characterData)
		{
			world->SendGmFlags(m_characterData->characterId, m_characterData->gmFlags);
		}
	}

	PacketParseResult Player::OnCheatSummon(game::IncomingPacket &packet)
	{
		// Require GM level 2 for teleport commands
		if (!HasGMLevel(gm_level::SeniorGm))
		{
			WLOG("Player " << m_characterData->name << " attempted to use summon command without sufficient privileges");
			return PacketParseResult::Pass;
		}

		String playerName;
		if (!(packet >> io::read_container<uint8>(playerName)))
		{
			return PacketParseResult::Disconnect;
		}

		std::weak_ptr weakThis{shared_from_this()};
		FetchCharacterLocationAsync([weakThis, playerName](bool succeeded, uint32 mapId, Vector3 position, Radian facing)
									{
				std::shared_ptr<Player> strongThis = weakThis.lock();
				if (!strongThis)
				{
					return;
				}

				// Resolve player by name
				Player* player = strongThis->m_manager.GetPlayerByCharacterName(playerName);
				if (!player)
				{
					// We could not find a player currently online with the given name, so we just teleport him in the database so that when he logs back in, he will be at the new location
					auto handler = [weakThis, playerName](bool succeeded) {
						if (auto strongThis = weakThis.lock())
						{
							if (!succeeded)
							{
								WLOG("Failed to summon player '" << playerName << "' in database because no such character exists");
							}
						}
						};

					// Execute
					strongThis->m_database.asyncRequest(std::move(handler), &IDatabase::TeleportCharacterByName, playerName, mapId, position, facing);
					return;
				}

				// Into our own instance: with several shards, the same place on the same map is not
				// enough to meet. Our instance is only valid for the map the location was taken on.
				const bool isStillThere = strongThis->HasCharacterGuid() && strongThis->GetCharacterData().mapId == mapId;
				player->TeleportIntoInstance(mapId, position, facing, isStillThere ? strongThis->m_instanceId : InstanceId{}); });

		return PacketParseResult::Pass;
	}
#endif

	bool Player::InitializeTransfer(uint32 map, const Vector3 &location, const float o, bool shouldLeaveNode, const bool landsSafely)
	{
		const std::shared_ptr<World> world = m_worldManager.GetWorldByInstanceId(m_instanceId);
		if (shouldLeaveNode && !world)
		{
			return false;
		}

		m_transferMap = map;
		m_transferPosition = location;
		m_transferFacing = o;
		m_landsSafely = landsSafely;

		if (shouldLeaveNode)
		{
			SendTransferPending(map);
			world->Leave(m_characterData->characterId, auth::world_left_reason::Teleport);
		}

		return true;
	}

	void Player::SendTransferPending(const uint32 mapId)
	{
		SendPacket([mapId](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::TransferPending);
			packet << io::write<uint32>(mapId);
			packet.Finish();
		});
	}

	void Player::CommitTransfer()
	{
		ILOG("Committing pending world transfer...");

		if (!m_newWorldAckHandler.IsEmpty())
		{
			ELOG("Failed to commit transfer because a pending transfer seems to exist!");
			return;
		}

		m_connection->sendSinglePacket([this](game::OutgoingPacket &packet)
									   {
			packet.Start(game::realm_client_packet::NewWorld);
			packet
				<< io::write<uint32>(m_transferMap)
				<< io::write<float>(m_transferPosition.x)
				<< io::write<float>(m_transferPosition.y)
				<< io::write<float>(m_transferPosition.z)
				<< io::write<float>(m_transferFacing);
			packet.Finish(); });

		m_newWorldAckHandler += RegisterAutoPacketHandler(game::client_realm_packet::MoveWorldPortAck, *this, &Player::OnMoveWorldPortAck);
	}

	void Player::SetInviterGuid(uint64 inviter)
	{
		m_inviterGuid = inviter;
	}

	void Player::SendPartyInvite(const String &inviterName)
	{
		m_connection->sendSinglePacket([&inviterName](game::OutgoingPacket &packet)
									   {
				packet.Start(game::realm_client_packet::GroupInvite);
				packet << io::write_dynamic_range<uint8>(inviterName);
				packet.Finish(); });
	}

	void Player::DeclineGroupInvite()
	{
		if (m_inviterGuid == 0)
		{
			return;
		}

		ASSERT(m_characterData);
		ASSERT(m_group);

		DLOG("Pending group invite from " << log_hex_digit(m_inviterGuid) << " declined by player " << log_hex_digit(m_characterData->characterId));

		// Find the group leader
		if (!m_group->RemoveInvite(m_characterData->characterId))
		{
			return;
		}

		// We are no longer a member of this group
		m_group.reset();

		// Notify the inviter if possible
		const auto player = m_manager.GetPlayerByCharacterGuid(m_inviterGuid);
		m_inviterGuid = 0;
		if (player)
		{
			const String &inviterName = GetCharacterName();
			player->SendPacket(
				[&inviterName](game::OutgoingPacket &packet)
				{
					packet.Start(game::realm_client_packet::GroupDecline);
					packet << io::write_dynamic_range<uint8>(inviterName);
					packet.Finish();
				});
		}
	}

	void Player::BuildPartyMemberStatsPacket(game::OutgoingPacket &packet, const uint32 groupUpdateFlags, const Player& viewer) const
	{
		packet.Start(game::realm_client_packet::PartyMemberStats);
		packet
			<< io::write_packed_guid(m_characterData->characterId)
			<< io::write<uint32>(groupUpdateFlags);

		if (groupUpdateFlags & group_update_flags::Status)
		{
			const uint16 flags = viewer.HasCharacterGuid()
				? GetReportedMemberStatus(m_characterData->mapId, m_instanceId, viewer.m_characterData->mapId, viewer.m_instanceId)
				: static_cast<uint16>(group_member_status::Online);
			packet << io::write<uint16>(flags);
		}

		if (groupUpdateFlags & group_update_flags::CurrentHP)
		{
			packet << io::write<uint16>(m_characterData->hp);
		}

		if (groupUpdateFlags & group_update_flags::MaxHP)
		{
			packet << io::write<uint16>(m_characterData->maxHp);
		}

		const uint32 powerType = m_characterData->powerType;
		if (groupUpdateFlags & group_update_flags::PowerType)
		{
			packet << io::write<uint8>(powerType);
		}

		if (groupUpdateFlags & group_update_flags::CurrentPower)
		{
			switch (powerType)
			{
			case power_type::Mana:
				packet << io::write<uint16>(m_characterData->mana);
				break;
			case power_type::Rage:
				packet << io::write<uint16>(m_characterData->rage);
				break;
			case power_type::Energy:
				packet << io::write<uint16>(m_characterData->energy);
				break;
			default:
				packet << io::write<uint16>(0);
				break;
			}
		}

		if (groupUpdateFlags & group_update_flags::MaxPower)
		{
			switch (powerType)
			{
			case power_type::Mana:
				packet << io::write<uint16>(m_characterData->maxMana);
				break;
			case power_type::Rage:
				packet << io::write<uint16>(m_characterData->maxRage);
				break;
			case power_type::Energy:
				packet << io::write<uint16>(m_characterData->maxEnergy);
				break;
			default:
				packet << io::write<uint16>(0);
				break;
			}
		}

		if (groupUpdateFlags & group_update_flags::Level)
		{
			packet << io::write<uint16>(m_characterData->level);
		}

		if (groupUpdateFlags & group_update_flags::Map)
		{
			packet << io::write<uint32>(m_characterData->mapId);
		}

		if (groupUpdateFlags & group_update_flags::Position)
		{
			const Vector3 location(m_characterData->position);
			packet << io::write<float>(location.x) << io::write<float>(location.y) << io::write<float>(location.z);
		}

		packet.Finish();
	}

	void Player::GuildChange(const uint64 guildId)
	{
		if (!m_characterData)
		{
			ELOG("Player tried to change guild without having character data");
			return;
		}

		m_characterData->guildId = guildId;

		const auto world = GetOwningWorld();
		if (!world)
		{
			return;
		}

		world->NotifyPlayerGuildChanged(m_characterData->characterId, guildId);
	}

	void Player::NotifyCharacterUpdate(uint32 mapId, InstanceId instanceId, const GamePlayerS &character, const uint32 timePlayed)
	{
		const uint8 previousLevel = m_characterData->level;

		m_characterData->mapId = mapId;
		m_characterData->instanceId = instanceId;
		// Sync the active class id and the full per-class data set (levels, talents, attribute
		// spending) from the character object so class switches made on the world node are persisted.
		const uint32 newActiveClassId = character.Get<uint32>(object_fields::Class);
		m_characterData->classId = newActiveClassId;

		// Capture the previously-known classes so newly-acquired ones can be detected below.
		std::set<uint32> previousClassIds;
		for (const auto& classData : m_characterData->knownClasses)
		{
			previousClassIds.insert(classData.classId);
		}

		ApplyCharacterSnapshot(*m_characterData, character, timePlayed);

		// Seed a default action bar for every class that just became known (its class-change spell was
		// learned, or it was switched into for the first time), mirroring character creation. This is
		// queued before SwitchActionBarClass so, when we are switching into the new class, its load
		// picks up the seeded layout. No-op for classes that were already known.
		for (const auto& classData : m_characterData->knownClasses)
		{
			if (previousClassIds.count(classData.classId) == 0)
			{
				SeedDefaultActionButtons(classData.classId);
			}
		}

		// A class switch made on the world node swaps the active class's action bar: persist the
		// previous class's bar and load (and send to the client) the new class's bar.
		SwitchActionBarClass(newActiveClassId);

		m_characterData->isGameMaster = (m_gmLevel > 0);

		if (previousLevel != m_characterData->level)
		{
			m_modules.OnLevelChanged(*this, previousLevel);
		}
	}

	InstanceId Player::ResolveDungeonInstanceId(const MapId mapId) const
	{
		const proto::MapEntry* mapEntry = m_project.maps.getById(mapId);
		if (!mapEntry)
		{
			return {};
		}

		// Global maps don't need special instance resolution
		if (mapEntry->instancetype() == proto::MapEntry_MapInstanceType_GLOBAL)
		{
			return {};
		}

		// For dungeon/raid maps, check group binding first, then personal binding
		if (m_group && m_group->IsCreated())
		{
			const InstanceId groupInstance = m_group->InstanceBindingForMap(mapId);
			if (!groupInstance.is_nil())
			{
				return groupInstance;
			}

			// No group binding yet - check if the leader is currently inside that
			// dungeon.  If so, adopt the leader's instance as the group binding so
			// that other members entering the dungeon join the same instance. A leader
			// who is only visiting (GM port into someone else's run) never binds the group.
			const uint64 leaderGuid = m_group->GetLeader();
			if (leaderGuid != 0 && leaderGuid != GetCharacterGuid())
			{
				Player* leader = m_manager.GetPlayerByCharacterGuid(leaderGuid);
				if (leader && leader->HasCharacterGuid() && !leader->IsVisitingInstance())
				{
					const auto& leaderData = leader->GetCharacterData();
					if (leaderData.mapId == mapId && !leaderData.instanceId.is_nil())
					{
						m_group->AddInstanceBinding(leaderData.instanceId, mapId);
						return leaderData.instanceId;
					}
				}
			}
		}

		// Check personal dungeon binding
		return m_dungeonBindings.Find(mapId);
	}

	void Player::SetDungeonBinding(const MapId mapId, const InstanceId instanceId)
	{
		m_dungeonBindings.Set(mapId, instanceId);
	}

	void Player::ClearDungeonBinding(const MapId mapId)
	{
		m_dungeonBindings.Remove(mapId);
	}

	void Player::ClearDungeonBindingByInstanceId(const InstanceId instanceId)
	{
		m_dungeonBindings.RemoveByInstanceId(instanceId);
	}

	void Player::SendAuthChallenge()
	{
		// We will start accepting LogonChallenge packets from the client
		RegisterPacketHandler(game::client_realm_packet::AuthSession, *this, &Player::OnAuthSession);

		// Send the LogonChallenge packet to the client including our generated seed
		m_connection->sendSinglePacket([this](game::OutgoingPacket &packet)
									   {
			packet.Start(game::realm_client_packet::AuthChallenge);
			packet << io::write<uint32>(m_seed);
			packet.Finish(); });
	}

	void Player::InitializeSession(const BigNumber &sessionKey)
	{
		m_sessionKey = sessionKey;
		m_manager.OnAuthenticated(*this);

		// Notify about success
		DLOG("CLIENT_AUTH_SESSION: Success!");

		// Send the (unencrypted) success response to the client. The AuthSessionResponse is always sent
		// unencrypted so that the failure case - where we never receive a session key and cannot encrypt -
		// can be delivered the same way. Encryption is initialized right after, for all following packets.
		m_connection->sendSinglePacket([](game::OutgoingPacket &packet)
									   {
			packet.Start(game::realm_client_packet::AuthSessionResponse);
			packet << io::write<uint8>(game::auth_result::Success);	// TODO: Write real packet content
			packet.Finish(); });

		// Initialize encryption for all packets following the AuthSessionResponse.
		HMACHash hash;
		m_connection->GetCrypt().GenerateKey(hash, m_sessionKey);
		m_connection->GetCrypt().SetKey(hash.data(), hash.size());
		m_connection->GetCrypt().Init();

		// Send RealmConfig: which races and classes are disabled
		m_connection->sendSinglePacket([this](game::OutgoingPacket &packet)
									   {
			packet.Start(game::realm_client_packet::RealmConfig);

			std::vector<uint8> disabledRaces;
			for (const auto& race : m_project.races.getTemplates().entry())
			{
				if (race.has_disabled() && race.disabled())
				{
					disabledRaces.push_back(static_cast<uint8>(race.id()));
				}
			}

			std::vector<uint8> disabledClasses;
			for (const auto& cls : m_project.classes.getTemplates().entry())
			{
				if (cls.has_disabled() && cls.disabled())
				{
					disabledClasses.push_back(static_cast<uint8>(cls.id()));
				}
			}

			packet << io::write<uint8>(static_cast<uint8>(disabledRaces.size()));
			for (const uint8 id : disabledRaces)
			{
				packet << io::write<uint8>(id);
			}
			packet << io::write<uint8>(static_cast<uint8>(disabledClasses.size()));
			for (const uint8 id : disabledClasses)
			{
				packet << io::write<uint8>(id);
			}

			packet.Finish(); });

		// Enable CharEnum packets
		RegisterPacketHandler(game::client_realm_packet::CharEnum, *this, &Player::OnCharEnum);
		RegisterPacketHandler(game::client_realm_packet::CreateChar, *this, &Player::OnCreateChar);
		RegisterPacketHandler(game::client_realm_packet::CheckCharacterName, *this, &Player::OnCheckCharacterName);
		RegisterPacketHandler(game::client_realm_packet::DeleteChar, *this, &Player::OnDeleteChar);
		// These count from the moment the client enters a world, which is before its character is there.
		RegisterPacketHandler(game::client_realm_packet::LogoutRequest, *this, &Player::OnLogoutRequest);
		RegisterPacketHandler(game::client_realm_packet::NodeConnectionLost, *this, &Player::OnNodeConnectionLost);
		RegisterPacketHandler(game::client_realm_packet::SetCharacterOrder, *this, &Player::OnSetCharacterOrder);
		RegisterPacketHandler(game::client_realm_packet::EnterWorld, *this, &Player::OnEnterWorld);
		RegisterPacketHandler(game::client_realm_packet::LeaveLoginQueue, *this, &Player::OnLeaveLoginQueue);
	}

	void Player::SendProxyPacket(uint16 packetId, const std::vector<char> &buffer)
	{
		const auto bufferSize = buffer.size();
		if (bufferSize == 0)
		{
			return;
		}

		// Write native packet
		mmo::Buffer &sendBuffer = m_connection->getSendBuffer();
		io::StringSink sink(sendBuffer);

		// Get the end of the buffer (needed for encryption)
		const size_t bufferPos = sendBuffer.size();

		game::Protocol::OutgoingPacket packet(sink, true);
		packet.Start(packetId);
		packet
			<< io::write_range(buffer);
		packet.Finish();

		m_connection->GetCrypt().EncryptSend(reinterpret_cast<uint8 *>(&sendBuffer[bufferPos]), game::Crypt::CryptedSendLength);
		m_connection->flush();
	}

	void Player::EnableEnterWorldPacket(const bool enable)
	{
		if (enable)
		{
			RegisterPacketHandler(game::client_realm_packet::EnterWorld, *this, &Player::OnEnterWorld);
		}
		else
		{
			ClearPacketHandler(game::client_realm_packet::EnterWorld);
		}
	}

	void Player::EnableProxyPackets(const bool enable)
	{
		ASSERT(!enable || m_proxyHandlers.IsEmpty());

		// First clear potential existing proxy and module handlers (always)
		m_proxyHandlers.Clear();
		m_moduleHandlers.Clear();

		if (enable)
		{
			// Everything the world node handles
			for (uint16 opCode = 0; opCode < game::client_realm_packet::Count_; ++opCode)
			{
				const game::ClientOpcodeInfo* info = game::GetClientOpcodeInfo(opCode);
				if (!info || info->target != game::PacketTarget::Node)
				{
					continue;
				}
#if !MMO_WITH_DEV_COMMANDS
				if (info->minGmLevel > 0)
				{
					continue;
				}
#endif
				m_proxyHandlers += RegisterAutoPacketHandler(opCode, *this, &Player::OnProxyPacket);
			}

			// Mail packet handlers (list/read/delete are realm-side, send/take go to the world node for escrow)
			RegisterPacketHandler(game::client_realm_packet::MailListRequest, *this, &Player::OnMailListRequest);
			RegisterPacketHandler(game::client_realm_packet::MailDelete, *this, &Player::OnMailDelete);
			RegisterPacketHandler(game::client_realm_packet::MailMarkRead, *this, &Player::OnMailMarkRead);

#if MMO_WITH_DEV_COMMANDS
			m_proxyHandlers += RegisterAutoPacketHandler(game::client_realm_packet::CheatGodmode, *this, &Player::OnCheatGmFlag);
			m_proxyHandlers += RegisterAutoPacketHandler(game::client_realm_packet::CheatInvisible, *this, &Player::OnCheatGmFlag);
#endif

			RegisterPacketHandler(game::client_realm_packet::ChatMessage, *this, &Player::OnChatMessage);
			RegisterPacketHandler(game::client_realm_packet::NameQuery, *this, &Player::OnNameQuery);
			RegisterPacketHandler(game::client_realm_packet::GuildQuery, *this, &Player::OnGuildQuery);
			RegisterPacketHandler(game::client_realm_packet::CreatureQuery, *this, &Player::OnDbQuery);
			RegisterPacketHandler(game::client_realm_packet::ItemQuery, *this, &Player::OnDbQuery);
			RegisterPacketHandler(game::client_realm_packet::QuestQuery, *this, &Player::OnDbQuery);
			RegisterPacketHandler(game::client_realm_packet::ObjectQuery, *this, &Player::OnDbQuery);
			RegisterPacketHandler(game::client_realm_packet::SetActionBarButton, *this, &Player::OnSetActionBarButton);
			RegisterPacketHandler(game::client_realm_packet::GroupInvite, *this, &Player::OnGroupInvite);
			RegisterPacketHandler(game::client_realm_packet::GroupUninvite, *this, &Player::OnGroupUninvite);
			RegisterPacketHandler(game::client_realm_packet::GroupAccept, *this, &Player::OnGroupAccept);
			RegisterPacketHandler(game::client_realm_packet::GroupDecline, *this, &Player::OnGroupDecline);
			RegisterPacketHandler(game::client_realm_packet::GroupLeave, *this, &Player::OnGroupLeave);
			RegisterPacketHandler(game::client_realm_packet::GroupDisband, *this, &Player::OnGroupDisband);
			RegisterPacketHandler(game::client_realm_packet::SetLootMethod, *this, &Player::OnSetLootMethod);
			RegisterPacketHandler(game::client_realm_packet::ResetInstances, *this, &Player::OnResetInstances);
			RegisterPacketHandler(game::client_realm_packet::PartyPing, *this, &Player::OnPartyPing);
			RegisterPacketHandler(game::client_realm_packet::ChannelJoin, *this, &Player::OnChannelJoin);
			RegisterPacketHandler(game::client_realm_packet::ChannelLeave, *this, &Player::OnChannelLeave);
			RegisterPacketHandler(game::client_realm_packet::GmShutdown, *this, &Player::OnGmShutdown);
			RegisterPacketHandler(game::client_realm_packet::GmShardList, *this, &Player::OnGmShardList);
			RegisterPacketHandler(game::client_realm_packet::GmShardGoto, *this, &Player::OnGmShardGoto);
			RegisterPacketHandler(game::client_realm_packet::GmShardClose, *this, &Player::OnGmShardClose);
			RegisterPacketHandler(game::client_realm_packet::GmShardDrain, *this, &Player::OnGmShardDrain);
			RegisterPacketHandler(game::client_realm_packet::GmNodeList, *this, &Player::OnGmNodeList);
			RegisterPacketHandler(game::client_realm_packet::GmNodeRetire, *this, &Player::OnGmNodeRetire);
			RegisterPacketHandler(game::client_realm_packet::GmNodeRetireCancel, *this, &Player::OnGmNodeRetireCancel);
			RegisterPacketHandler(game::client_realm_packet::SwitchWorldNow, *this, &Player::OnSwitchWorldNow);

#if MMO_WITH_DEV_COMMANDS
			RegisterPacketHandler(game::client_realm_packet::CheatSetSubsystem, *this, &Player::OnCheatSetSubsystem);
			RegisterPacketHandler(game::client_realm_packet::CheatTeleportToPlayer, *this, &Player::OnCheatTeleportToPlayer);
			RegisterPacketHandler(game::client_realm_packet::CheatGhost, *this, &Player::OnCheatGhost);
			RegisterPacketHandler(game::client_realm_packet::CheatSummon, *this, &Player::OnCheatSummon);
			RegisterPacketHandler(game::client_realm_packet::CheatSetTimeOfDay, *this, &Player::OnCheatSetTimeOfDay);
#endif

			m_modules.RegisterPacketHandlers(*this, m_moduleHandlers);
		}
		else
		{
			ClearPacketHandler(game::client_realm_packet::ChatMessage);
			ClearPacketHandler(game::client_realm_packet::NameQuery);
			ClearPacketHandler(game::client_realm_packet::GuildQuery);
			ClearPacketHandler(game::client_realm_packet::CreatureQuery);
			ClearPacketHandler(game::client_realm_packet::ItemQuery);
			ClearPacketHandler(game::client_realm_packet::QuestQuery);
			ClearPacketHandler(game::client_realm_packet::SetActionBarButton);
			ClearPacketHandler(game::client_realm_packet::GroupInvite);
			ClearPacketHandler(game::client_realm_packet::GroupUninvite);
			ClearPacketHandler(game::client_realm_packet::GroupAccept);
			ClearPacketHandler(game::client_realm_packet::GroupDecline);

			ClearPacketHandler(game::client_realm_packet::ChannelJoin);
			ClearPacketHandler(game::client_realm_packet::ChannelLeave);
			ClearPacketHandler(game::client_realm_packet::GmShutdown);

#if MMO_WITH_DEV_COMMANDS
			ClearPacketHandler(game::client_realm_packet::CheatSetSubsystem);
			ClearPacketHandler(game::client_realm_packet::CheatTeleportToPlayer);
			ClearPacketHandler(game::client_realm_packet::CheatGhost);
			ClearPacketHandler(game::client_realm_packet::CheatSummon);
			ClearPacketHandler(game::client_realm_packet::CheatSetTimeOfDay);
#endif
		}
	}

	void Player::OnWorldPrepared(const std::shared_ptr<World>& world, const World::Ticket& ticket, const bool login)
	{
		if (login)
		{
			SendLoginVerifyWorld();
		}

		game::EnterNodeData data;
		data.isDirect = true;
		data.address = world->GetPublicAddress();
		data.port = world->GetPublicPort();
		data.ticketId = ticket.id;
		data.characterId = m_characterData->characterId;
		SendEnterNode(data);
	}

	void Player::SendEnterNode(const game::EnterNodeData& data)
	{
		SendPacket([&data](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::EnterNode);
			packet << data;
			packet.Finish();
		});
	}

	void Player::SendLoginVerifyWorld()
	{
		SendPacket([this](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::LoginVerifyWorld);
			packet
				<< io::write<uint32>(m_characterData->mapId)
				<< io::write<float>(m_characterData->position.x)
				<< io::write<float>(m_characterData->position.y)
				<< io::write<float>(m_characterData->position.z)
				<< io::write<float>(m_characterData->facing.GetValueRadians());
			packet.Finish();
		});
	}

	void Player::StoreDungeonBinding(const InstanceId& instanceId)
	{
		// A GM who followed a player in is a visitor: never bind them or their group to that instance.
		const MapId mapId = m_characterData->mapId;
		if (!IsDungeonMap(mapId) || instanceId.is_nil() || m_joinedByInstanceOverride)
		{
			return;
		}

		if (m_group && m_group->IsCreated())
		{
			// Assign to group (ownership goes to group leader)
			m_group->AddInstanceBinding(instanceId, mapId);
			DLOG("Stored dungeon instance binding for group " << m_group->GetId() << " on map " << mapId);
		}
		else
		{
			// Assign to this player personally
			SetDungeonBinding(mapId, instanceId);
			DLOG("Stored personal dungeon instance binding on map " << mapId);
		}
	}

	void Player::OnWorldJoined(const std::shared_ptr<World> &world, const InstanceId instanceId)
	{
		DLOG("World join succeeded on instance id " << instanceId);

		m_isInGame = true;
		m_shardService.OnEntered(m_characterData->characterId);
		m_world = world;
		m_instanceId = instanceId;
		NotifyWorldNodeChanged(world.get());

		EnableProxyPackets(true);

		ASSERT(m_characterData);
		m_characterData->instanceId = instanceId;
		m_manager.GetDungeonEntrances().SetInstance(m_characterData->characterId, m_joinedByInstanceOverride ? InstanceId{} : instanceId);

		StoreDungeonBinding(instanceId);
		if (!m_entry.IsDirect())
		{
			SendLoginVerifyWorld();
		}

		// Tell the client which subsystems it may use on this world node
		SendFullSubsystemStatus();
		SendGmFlagStatus();
#ifdef MMO_WITH_DEV_COMMANDS
		ForwardGmFlagsToWorld();
#endif

		// Send Message of the Day to the player
		String motd = GetManager().GetMessageOfTheDay();
		if (!motd.empty())
		{
			SendMessageOfTheDay(motd);
		}

		// A shutdown already counting down is announced once to players arriving late
		if (const ShutdownManager* shutdown = GetManager().GetShutdownManager(); shutdown && shutdown->IsPending())
		{
			SendShutdownCountdown(shutdown->GetRemainingSeconds());
		}

		SendWorldNotice();
		m_isClosingShown = false;
		SendClosingState();

		// Modules set up their per-character state (friend list, friend and guild online notification)
		m_modules.OnEnteredWorld(*this);

		// Join the character's effective chat channels and send the channel list to the client.
		LoadAndJoinChatChannels();

		// If we have a group, either it is already loaded (in which case we just send the group data to all members) or we wait for it to load
		if (m_group)
		{
			if (m_group->IsLoaded())
			{
				m_group->SendUpdate();

				if (auto world = GetWorld())
				{
					NotifyWorldOfGroup(*world);
				}
			}
			else
			{
				m_onGroupLoaded = m_group->loaded.connect(this, &Player::OnGroupLoaded);
			}
		}

		// Action bars are stored per known class; load the bar for the character's active class.
		m_actionButtonClassId = m_characterData->classId;

		std::weak_ptr weakThis = shared_from_this();
		auto handler = [weakThis](const std::optional<ActionButtons> &actionButtons)
		{
			if (const auto strongThis = weakThis.lock())
			{
				strongThis->OnActionButtons(actionButtons.value_or(ActionButtons{}));
			}
		};

		m_database.asyncRequestKeyed(m_characterData->characterId, std::move(handler), &IDatabase::GetActionButtons, m_characterData->characterId, m_actionButtonClassId);

		ReplayHeldPackets();
	}

	void Player::OnWorldChanged(const std::shared_ptr<World> &world, const InstanceId instanceId)
	{
		DLOG("World change succeeded on instance id " << instanceId);
		m_shardService.OnEntered(m_characterData->characterId);

		m_world = world;
		m_instanceId = instanceId;
		NotifyWorldNodeChanged(world.get());

		// The new node may offer different subsystems than the previous one.
		SendFullSubsystemStatus();
		SendGmFlagStatus();
#ifdef MMO_WITH_DEV_COMMANDS
		ForwardGmFlagsToWorld();
#endif

		ASSERT(m_characterData);
		m_characterData->instanceId = instanceId;
		m_manager.GetDungeonEntrances().SetInstance(m_characterData->characterId, m_joinedByInstanceOverride ? InstanceId{} : instanceId);

		// The character spawned with its group id only; the group's loot rules (loot master included)
		// are not part of the character data, so the new instance must be told them as on login.
		if (m_group && m_group->IsCreated() && m_characterData->groupId == m_group->GetId())
		{
			NotifyWorldOfGroup(*world);
			m_group->GatherMembers();
		}

		StoreDungeonBinding(instanceId);

		SendWorldNotice();
		SendClosingState();

		// GMs ghosting this character follow it into its new instance.
		PullGhostsAlong();
	}

	void Player::OnWorldJoinFailed(const game::player_login_response::Type response)
	{
		ELOG("World join failed");
		LeaveLoginQueue();
		if (m_characterData)
		{
			m_shardService.CancelQueue(m_characterData->characterId);
			m_shardService.OnJoinFailed(m_characterData->characterId);
		}
		SetCharacterData(std::nullopt);

		// The client returns to the character list, so it must be able to try again.
		EnableEnterWorldPacket(true);

		m_connection->sendSinglePacket([response](game::OutgoingPacket &outPacket)
									   {
			outPacket.Start(game::realm_client_packet::EnterWorldFailed);
			outPacket << io::write<uint8>(response);
			outPacket.Finish(); });
	}

	void Player::OnWorldTransferAborted(const game::TransferAbortReason reason)
	{
		ELOG("World transfer to map " << m_transferMap << " aborted: " << reason);

		// The character is on no world node any more and the client shows a loading screen, so the
		// only way on is the character selection.
		ReturnToCharacterSelection(game::player_login_response::NoWorldServer);
	}

	void Player::OnWorldLeft(const std::shared_ptr<World> &world, auth::WorldLeftReason reason)
	{
		const WorldEntry::LeftAction action = m_entry.OnLeft(reason);
		if (action == WorldEntry::LeftAction::Ignore)
		{
			WLOG("Player left a world node that no longer had the character");
			return;
		}

		// We no longer care about the world node
		m_worldDestroyed.disconnect();
		m_world.reset();
		m_joiningWorld.reset();

		// Save action bar (under the class it currently belongs to)
		SaveActionButtonsIfPending();

		if (action != WorldEntry::LeftAction::ChangeShard && action != WorldEntry::LeftAction::ShowLoadingScreen)
		{
			AbortShardChange();
		}

		switch (action)
		{
		case WorldEntry::LeftAction::ChangeShard:
			RunShardChange(m_shardChange.OnCharacterReleased());
			break;

		case WorldEntry::LeftAction::ShowLoadingScreen:
			RunShardChange(m_shardChange.OnAdoptionFailed());
			break;

		case WorldEntry::LeftAction::FinishLogout:
			FinishLogout();
			break;

		case WorldEntry::LeftAction::ChangeMap:
			// We were removed from the old world node - now we can move on to the new one
			CommitTransfer();
			break;

		case WorldEntry::LeftAction::ReturnConnectionLost:
			ReturnToCharacterSelection(game::player_login_response::ConnectionLost);
			break;

		case WorldEntry::LeftAction::ReturnUnreachable:
			ReturnToCharacterSelection(game::player_login_response::NoWorldServer);
			break;

		default:
			// Finally destroy this instance
			ILOG("Left world instance because of a disconnect");
			Destroy();
			break;
		}
	}

	void Player::FinishLogout()
	{
		AbortShardChange();

		// A transfer may be waiting for the client to acknowledge the new map.
		m_newWorldAckHandler.Clear();
		m_world.reset();
		m_joiningWorld.reset();
		NotifyWorldNodeChanged(nullptr);
		m_entry.Reset();
		m_heldPackets.clear();
		m_heldPacketBytes = 0;
		SaveActionButtonsIfPending();

		// A ghost link lasts until either character logs out.
		EndGhostLinksToMe();
		m_ghostTargetGuid = 0;
		if (m_characterData)
		{
			m_modules.OnLeftWorld(*this);
			m_shardService.OnLeft(m_characterData->characterId, false);
		}
		m_isInGame = false;
		SetCharacterData(std::nullopt);
		// Clear group and invite state so a fresh EnterWorld starts with no stale membership.
		m_group.reset();
		m_inviterGuid = 0;
		// A pending GM instance override belongs to this session only.
		m_pendingInstanceOverride.reset();
		m_joinedByInstanceOverride = false;
		EnableProxyPackets(false);
		EnableEnterWorldPacket(true);
		ILOG("Successfully logged out");

		SendPacket([](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::LogoutResponse);
			packet.Finish();
		});
	}

	void Player::SetCharacterData(std::optional<CharacterData> characterData)
	{
		m_characterData = std::move(characterData);
		m_manager.OnCharacterChanged(*this);
	}

	void Player::OnCharacterData(const std::optional<CharacterData> characterData)
	{
		if (!characterData)
		{
			OnWorldJoinFailed(game::player_login_response::NoCharacter);
			return;
		}

		SetCharacterData(characterData);
		m_characterData->isGameMaster = (m_gmLevel > 0);
		m_characterData->gmFlags = SanitizeGmFlags(m_characterData->gmFlags, m_gmLevel);

		// This session may have hosted another character before (logging out returns the client to
		// character selection without dropping the session). Dungeon bindings belong to a single
		// character, so hand them over to the character entering the world now - otherwise it would
		// be sent into the dungeon instance the previous character left behind.
		m_dungeonBindings.SetOwner(m_characterData->characterId);

		// Server-side guard: reject enter-world if the character's race or class is disabled
		const auto* raceEntry = m_project.races.getById(m_characterData->raceId);
		if (raceEntry && raceEntry->has_disabled() && raceEntry->disabled())
		{
			WLOG("Blocked enter-world for character 0x" << std::hex << m_characterData->characterId << ": race " << m_characterData->raceId << " is disabled");
			SetCharacterData(std::nullopt);
			OnWorldJoinFailed(game::player_login_response::RaceOrClassDisabled);
			return;
		}

		const auto* classEntry = m_project.classes.getById(m_characterData->classId);
		if (classEntry && classEntry->has_disabled() && classEntry->disabled())
		{
			WLOG("Blocked enter-world for character 0x" << std::hex << m_characterData->characterId << ": class " << m_characterData->classId << " is disabled");
			SetCharacterData(std::nullopt);
			OnWorldJoinFailed(game::player_login_response::RaceOrClassDisabled);
			return;
		}

		if (m_characterData->groupId != 0)
		{
			auto groupIt = PlayerGroup::ms_groupsById.find(m_characterData->groupId);
			if (groupIt != PlayerGroup::ms_groupsById.end())
			{
				m_group = groupIt->second;
				m_group->CreateFromDatabase();
			}
			else
			{
				ELOG("Failed to restore character group: Group does not seem to exist!");
				m_characterData->groupId = 0;
			}
		}

		// Add potentially missing default spells from class data
		std::set<uint32> spellsAdded;
		if (const proto::ClassEntry *classEntry = m_project.classes.getById(m_characterData->classId))
		{
			for (const auto &classSpellEntry : classEntry->spells())
			{
				if (m_characterData->level < classSpellEntry.level())
				{
					continue;
				}

				if (std::find_if(m_characterData->spellIds.begin(), m_characterData->spellIds.end(), [&classSpellEntry](const uint32 spellId)
								 { return spellId == classSpellEntry.spell(); }) == m_characterData->spellIds.end())
				{
					m_characterData->spellIds.push_back(classSpellEntry.spell());
					spellsAdded.insert(classSpellEntry.spell());

					DLOG("Added new spell " << classSpellEntry.spell() << " to character because he did not yet know this spell but should have known base on class!");
				}
			}
		}

		// Add potentially missing racial spells, so existing characters learn racials added later
		if (const proto::RaceEntry *raceEntry = m_project.races.getById(m_characterData->raceId))
		{
			for (const uint32 racialSpellId : AppendRacialSpells(*raceEntry, m_project.spells, m_characterData->spellIds))
			{
				spellsAdded.insert(racialSpellId);
				DLOG("Added racial spell " << racialSpellId << " to character because its race grants it");
			}
		}

		// TODO: Persist added spells back in database

		// No override or ghost link from an earlier character may redirect this one.
		m_pendingInstanceOverride.reset();
		m_ghostTargetGuid = 0;

		m_wasJoinRefused = false;
		EnterMap(true, std::nullopt);
	}

	bool Player::IsDungeonMap(const MapId mapId) const
	{
		const proto::MapEntry* map = m_project.maps.getById(mapId);
		return map && map->instancetype() != proto::MapEntry_MapInstanceType_GLOBAL;
	}

	void Player::EnterMap(const bool login, const std::optional<InstanceId>& overrideInstance)
	{
		ASSERT(m_characterData);

		const uint64 characterGuid = m_characterData->characterId;
		const MapId mapId = m_characterData->mapId;
		m_joinedByInstanceOverride = false;

		if (IsDungeonMap(mapId))
		{
			InstanceId instanceId = overrideInstance ? *overrideInstance : ResolveDungeonInstanceId(mapId);
			m_joinedByInstanceOverride = overrideInstance.has_value();
			if (login && instanceId.is_nil())
			{
				// A new session knows nothing about the dungeon, but the instance may still run.
				const std::optional<DungeonEntrance> entrance = m_manager.GetDungeonEntrances().Find(characterGuid);
				if (entrance && !entrance->instance.is_nil() && m_worldManager.GetWorldByInstanceId(entrance->instance))
				{
					instanceId = entrance->instance;
				}
			}
			DLOG("Resolved dungeon instance id for map " << mapId << ": " << instanceId);

			std::optional<NodeId> existingNode;
			bool isRunning = false;
			if (const auto world = m_worldManager.GetWorldByInstanceId(instanceId))
			{
				existingNode = world->GetNodeId();
				isRunning = world->HasReportedInstance(instanceId);
			}

			// The dungeon the character was in is gone. It would stand somewhere in the middle of a new one,
			// which its group may have opened already.
			if (login && !overrideInstance)
			{
				if (const std::optional<DungeonEntrance> entrance =
					m_manager.GetDungeonEntrances().FindIfInstanceIsGone(characterGuid, instanceId, existingNode.has_value()))
				{
					ILOG("Character " << log_hex_digit(characterGuid) << " logs in outside of the dungeon map " << mapId << ", its instance is gone");
					m_manager.GetDungeonEntrances().Remove(characterGuid);
					m_characterData->mapId = entrance->mapId;
					m_characterData->position = entrance->position;
					m_characterData->facing = Radian(entrance->facing);
					EnterMap(true, std::nullopt);
					return;
				}
			}

			if (instanceId.is_nil())
			{
				instanceId = GenerateInstanceId();
			}

			const std::optional<NodeId> node = m_shardService.PlaceInDungeon(characterGuid, mapId, instanceId, existingNode, isRunning);
			if (!node)
			{
				WLOG("No world node hosts the dungeon map " << mapId);
				OnEnterMapFailed(login);
				return;
			}

			// The node creates an instance it does not know. Binding the group right away makes members
			// that enter in the same moment meet in there.
			if (const auto world = m_worldManager.GetWorldById(*node))
			{
				world->ExpectInstance(instanceId);
			}
			StoreDungeonBinding(instanceId);

			JoinWorldNode(Placement{ *node, instanceId }, login);
			return;
		}

		if (overrideInstance && m_shardService.PlaceInto(characterGuid, *overrideInstance, m_locale))
		{
			m_joinedByInstanceOverride = true;
			JoinWorldNode(Placement{ m_shardService.GetDirectory().Find(*overrideInstance)->node, *overrideInstance }, login);
			return;
		}

		PlacementRequest request;
		request.characterGuid = characterGuid;
		request.mapId = mapId;
		request.locale = m_locale;
		request.isGameMaster = m_gmLevel > 0;
		if (m_group && m_group->IsCreated() && m_group->IsMember(characterGuid))
		{
			request.groupLeader = m_group->GetLeader();
			for (const auto& [memberGuid, member] : m_group->GetMembers())
			{
				request.groupMembers.push_back(memberGuid);
			}
		}

		// The answer comes later if the shard has to be created first. By then the session may be
		// gone, or play another character.
		const auto getSession = [weakThis = weak_from_this(), characterGuid]() -> std::shared_ptr<Player>
		{
			const auto strongThis = weakThis.lock();
			return strongThis && !strongThis->m_destroyed && strongThis->GetCharacterGuid() == characterGuid ? strongThis : nullptr;
		};

		if (!login)
		{
			m_shardService.PlaceInGame(request, [getSession](const std::optional<Placement>& placement)
			{
				if (const auto strongThis = getSession(); strongThis && placement)
				{
					strongThis->JoinWorldNode(*placement, false);
				}
				else if (strongThis)
				{
					strongThis->OnEnterMapFailed(false);
				}
			});
			return;
		}

		m_shardService.PlaceAtLogin(request, [getSession](const LoginResult& result)
		{
			const auto strongThis = getSession();
			if (!strongThis)
			{
				return;
			}

			if (const auto* placement = std::get_if<Placement>(&result))
			{
				strongThis->JoinWorldNode(*placement, true);
			}
			else if (const auto* queued = std::get_if<Queued>(&result))
			{
				strongThis->WaitInLoginQueue(queued->position);
			}
			else
			{
				strongThis->OnEnterMapFailed(true);
			}
		});
	}

	void Player::JoinWorldNode(const Placement& placement, const bool login)
	{
		const std::shared_ptr<World> world = m_worldManager.GetWorldById(placement.node);
		if (!world)
		{
			OnJoinRefused(login);
			return;
		}

		// It has its place now, so it no longer waits.
		m_queuedCharacterGuid = 0;
		m_queuePositionChanged.disconnect();
		m_queuePlaceReady.disconnect();

		m_worldNotice.reset();
		if (placement.groupRulePaused)
		{
			m_worldNotice = game::world_notice::GroupMovePaused;
		}
		else if (placement.groupShardFull)
		{
			m_worldNotice = game::world_notice::GroupWorldFull;
		}

		// The world node puts the character into this instance.
		m_characterData->instanceId = placement.shard;

		SyncCharacterGroupId();
		m_joiningWorld = world;

		std::optional<World::Ticket> ticket;
		if (world->IsDirect())
		{
			ticket.emplace();
			if (!game::GenerateTicketId(ticket->id))
			{
				ELOG("No secure random numbers available, cannot send a character to its world node");
				m_joiningWorld.reset();
				OnEnterMapFailed(login);
				return;
			}
			ticket->key = game::DeriveTicketKey(m_sessionKey, ticket->id, m_characterData->characterId);
		}
		else
		{
			// Ahead of everything the node sends for the character.
			SendEnterNode({});
		}
		m_entry.BeginJoin(ticket ? ticket->id : 0);

		world->Join(*m_characterData, m_accountFeatures, m_locale, m_gmLevel, ticket, std::exchange(m_landsSafely, false), MakeJoinCallback(world, ticket, login, placement.shard));

		// Right behind the join request, so the node has it before it saves anything of the character.
		m_modules.OnJoiningWorld(*this, *world);
	}

	JoinWorldCallback Player::MakeJoinCallback(const std::shared_ptr<World>& world, const std::optional<World::Ticket>& ticket, const bool login, const InstanceId& target)
	{
		std::weak_ptr weakThis = shared_from_this();
		std::weak_ptr weakWorld = world;
		return [weakThis, weakWorld, login, ticket, characterGuid = m_characterData->characterId, target](const InstanceId instanceId, const JoinAnswer answer)
		{
			const auto strongWorld = weakWorld.lock();
			if (answer == JoinAnswer::Failed && strongWorld)
			{
				strongWorld->ForgetExpectedInstance(target);
			}

			const auto strongThis = weakThis.lock();
			if (!strongThis || strongThis->m_destroyed || strongThis->GetCharacterGuid() != characterGuid)
			{
				return;
			}

			if (answer == JoinAnswer::Prepared)
			{
				if (strongThis->m_entry.OnPrepared() && strongWorld && ticket)
				{
					strongThis->OnWorldPrepared(strongWorld, *ticket, login);
				}
				return;
			}

			if (answer == JoinAnswer::Failed || !strongWorld)
			{
				strongThis->m_joiningWorld.reset();
				switch (strongThis->m_entry.OnJoinFailed())
				{
				case WorldEntry::FailureAction::TryElsewhere:
					strongThis->OnJoinRefused(login);
					break;
				case WorldEntry::FailureAction::ShowLoadingScreen:
					strongThis->RunShardChange(strongThis->m_shardChange.OnAdoptionFailed());
					break;
				case WorldEntry::FailureAction::FinishLogout:
					strongThis->FinishLogout();
					break;
				case WorldEntry::FailureAction::ReturnToSelection:
					strongThis->ReturnToCharacterSelection(game::player_login_response::NoWorldServer);
					break;
				}
				return;
			}

			strongThis->m_shardChange.OnArrived();
			if (!strongThis->m_entry.OnJoined())
			{
				// The order to give the character back is on its way.
				return;
			}

			strongThis->m_joiningWorld.reset();
			if (login)
			{
				strongThis->OnWorldJoined(strongWorld, instanceId);
			}
			else
			{
				strongThis->OnWorldChanged(strongWorld, instanceId);
			}
		};
	}

	bool Player::CanChangeShardSeamlessly(const World* target) const
	{
		return target && target->IsDirect() && m_entry.IsDirect() && IsSubsystemAvailable(game::subsystem::SeamlessShards);
	}

	void Player::OnShardMoveReady(const World& world, const InstanceId& target)
	{
		if (!m_characterData || m_entry.GetPhase() != WorldEntry::Phase::InWorld || m_world.lock().get() != &world)
		{
			return;
		}

		const uint64 characterGuid = m_characterData->characterId;
		const ShardDirectory& directory = m_shardService.GetDirectory();
		const std::optional<ShardDirectory::Location> location = directory.Locate(target);
		if (!location || directory.GetReservation(characterGuid) != target)
		{
			DLOG("Character " << log_hex_digit(characterGuid) << " no longer has to go to shard " << target);
			return;
		}

		const std::shared_ptr<World> targetWorld = m_worldManager.GetWorldById(location->node);
		if (!CanChangeShardSeamlessly(targetWorld.get()))
		{
			// Switched off since the node was asked.
			if (m_shardService.IsMoveOrdered(characterGuid))
			{
				m_shardService.OnMoveGivenUp(characterGuid);
				GotoShardWithLoadingScreen(target);
				return;
			}
			world.RequestShardMove(characterGuid, target, m_shardService.IsMoveForced(characterGuid)
				? auth::shard_move_mode::ForcedLoadingScreen
				: auth::shard_move_mode::LoadingScreen);
			return;
		}

		AbortShardChange();

		World::Ticket ticket;
		if (!game::GenerateTicketId(ticket.id))
		{
			ELOG("No secure random numbers available, cannot send a character to another world node");
			m_shardService.OnMoveFailed(characterGuid);
			return;
		}
		ticket.key = game::DeriveTicketKey(m_sessionKey, ticket.id, characterGuid);

		m_shardChange.Begin(target, location->node, ticket.id, GetAsyncTimeMs());
		m_shardChangeNodeLost = targetWorld->destroyed.connect([this, ticketId = ticket.id](World&)
		{
			RunShardChange(m_shardChange.OnReservation(ticketId, auth::reservation_status::Lost));
		});
		targetWorld->ReserveCharacter(characterGuid, target, m_gmLevel, ticket);
	}

	void Player::OnShardMoveRefused()
	{
		if (!m_characterData || !m_shardService.IsMoveOrdered(m_characterData->characterId))
		{
			return;
		}

		const InstanceId target = m_shardService.GetDirectory().GetReservation(m_characterData->characterId);
		m_shardService.OnMoveGivenUp(m_characterData->characterId);
		GotoShardWithLoadingScreen(target);
	}

	void Player::OnReservationStatus(const uint64 ticketId, const auth::ReservationStatus status)
	{
		RunShardChange(m_shardChange.OnReservation(ticketId, status));
	}

	void Player::OnHandOverGivenUp(const uint64 ticketId)
	{
		RunShardChange(m_shardChange.OnHandOverGivenUp(ticketId));
	}

	void Player::SetTransit(const CharacterTransit& transit, const uint32 ordersSeen)
	{
		m_transit = transit;
		m_ordersSeen = ordersSeen;
	}

	void Player::CancelShardChange()
	{
		RunShardChange(m_shardChange.Cancel());
	}

	void Player::RunShardChange(const ShardChange::Action action)
	{
		if (action == ShardChange::Action::Nothing || !m_characterData)
		{
			return;
		}

		const uint64 characterGuid = m_characterData->characterId;
		const InstanceId target = m_shardChange.GetTarget();
		const bool isOrdered = m_shardService.IsMoveOrdered(characterGuid);

		switch (action)
		{
		case ShardChange::Action::SendPrepareNode:
			if (const auto world = m_worldManager.GetWorldById(m_shardChange.GetNode()))
			{
				game::EnterNodeData data;
				data.isDirect = true;
				data.address = world->GetPublicAddress();
				data.port = world->GetPublicPort();
				data.ticketId = m_shardChange.GetTicketId();
				data.characterId = characterGuid;
				SendPacket([&data](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::PrepareNode);
					packet << data;
					packet.Finish();
				});
			}
			break;

		case ShardChange::Action::OrderHandOver:
			m_transit.reset();
			m_ordersSeen = 0;
			if (const auto world = m_world.lock())
			{
				world->OrderHandOver(characterGuid, m_shardChange.GetTicketId(), m_shardChange.GetHandOverTime(GetAsyncTimeMs()));
			}
			break;

		case ShardChange::Action::RecallHandOver:
			if (const auto world = m_world.lock())
			{
				world->CancelShardMove(characterGuid);
			}
			break;

		case ShardChange::Action::DropReservation:
			DropShardReservation();
			break;

		case ShardChange::Action::Fail:
			DropShardReservation();
			m_shardService.OnMoveFailed(characterGuid);
			if (isOrdered)
			{
				SendSystemMessage("Changing the shard failed.");
			}
			break;

		case ShardChange::Action::StartOver:
			DropShardReservation();
			m_shardService.OnMoveGivenUp(characterGuid);
			if (isOrdered)
			{
				GotoShardWithLoadingScreen(target);
			}
			break;

		case ShardChange::Action::Adopt:
			AdoptCharacter();
			break;

		case ShardChange::Action::ShowLoadingScreen:
			ReenterMap();
			break;

		case ShardChange::Action::Nothing:
			break;
		}
	}

	void Player::DropShardReservation()
	{
		m_shardChangeNodeLost.disconnect();

		const uint64 characterGuid = m_characterData->characterId;
		const uint64 ticketId = m_shardChange.GetTicketId();
		m_worldManager.GetOrderJournal().End(characterGuid);
		if (const auto world = m_worldManager.GetWorldById(m_shardChange.GetNode()))
		{
			world->CancelReservation(characterGuid, ticketId);
		}
		if (!m_destroyed)
		{
			SendPacket([ticketId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::CancelNode);
				packet << io::write<uint64>(ticketId);
				packet.Finish();
			});
		}
	}

	void Player::AbortShardChange()
	{
		if (m_shardChange.IsActive() && m_characterData)
		{
			DropShardReservation();
		}
		m_shardChange = ShardChange();
	}

	void Player::AdoptCharacter()
	{
		m_shardChangeNodeLost.disconnect();

		const uint64 characterGuid = m_characterData->characterId;
		const InstanceId target = m_shardChange.GetTarget();
		const bool isOrdered = m_shardService.IsMoveOrdered(characterGuid);
		const auto unseenOrders = m_worldManager.GetOrderJournal().Take(characterGuid, m_ordersSeen);

		const std::shared_ptr<World> world = m_worldManager.GetWorldById(m_shardChange.GetNode());
		if (!world || !m_transit || !m_shardService.PlaceInto(characterGuid, target, m_locale))
		{
			RunShardChange(m_shardChange.OnAdoptionFailed());
			return;
		}

		ILOG("Character " << log_hex_digit(characterGuid) << " changes to shard " << target << " on world node " << world->GetWorldName());
		m_joinedByInstanceOverride = isOrdered;
		m_worldNotice.reset();
		m_characterData->instanceId = target;
		SyncCharacterGroupId();
		m_joiningWorld = world;
		m_entry.BeginShardChange(m_shardChange.GetTicketId());

		world->Adopt(*m_characterData, m_accountFeatures, m_locale, m_gmLevel, m_shardChange.GetTicketId(), *m_transit,
			MakeJoinCallback(world, std::nullopt, false, target));
		m_modules.OnJoiningWorld(*this, *world);
		world->ReplayOrders(unseenOrders);
	}

	void Player::ReenterMap()
	{
		WLOG("Character " << log_hex_digit(m_characterData->characterId) << " could not enter shard " << m_shardChange.GetTarget() << " - it enters its map again");
		if (m_joinedByInstanceOverride)
		{
			m_pendingInstanceOverride = InstanceOverride{ static_cast<MapId>(m_characterData->mapId), m_shardChange.GetTarget() };
		}

		DropShardReservation();
		m_shardService.OnJoinFailed(m_characterData->characterId);
		SendTransferPending(m_characterData->mapId);
		InitializeTransfer(m_characterData->mapId, m_characterData->position, m_characterData->facing.GetValueRadians());
		CommitTransfer();
	}

	void Player::OnJoinRefused(const bool login)
	{
		m_shardService.OnJoinFailed(m_characterData->characterId);

		if (m_wasJoinRefused)
		{
			OnEnterMapFailed(login);
			return;
		}

		WLOG("The world node did not take character " << log_hex_digit(m_characterData->characterId) << " - looking for another place");
		m_wasJoinRefused = true;

		// A visitor stays a visitor of that dungeon. A shard is chosen anew.
		const bool isVisitor = m_joinedByInstanceOverride && IsDungeonMap(m_characterData->mapId);
		EnterMap(login, isVisitor ? std::optional(m_characterData->instanceId) : std::nullopt);
	}

	void Player::WaitInLoginQueue(const uint32 position)
	{
		ASSERT(m_characterData);

		// The character is loaded again when it enters: other parts of the realm may change it while
		// it waits, as they do with every character that is offline.
		m_queuedCharacterGuid = m_characterData->characterId;
		SetCharacterData(std::nullopt);
		m_group.reset();
		EnableEnterWorldPacket(true);

		m_queuePositionChanged = m_shardService.queuePositionChanged.connect([this](const uint64 characterGuid, const uint32 newPosition)
		{
			if (characterGuid == m_queuedCharacterGuid)
			{
				SendLoginQueueStatus(newPosition);
			}
		});
		m_queuePlaceReady = m_shardService.queuePlaceReady.connect([this](const uint64 characterGuid)
		{
			if (characterGuid == m_queuedCharacterGuid)
			{
				SendPacket([](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::LoginQueueReady);
					packet.Finish();
				});
			}
		});

		SendLoginQueueStatus(position);
	}

	void Player::SendLoginQueueStatus(const uint32 position)
	{
		SendPacket([position](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::LoginQueueStatus);
			packet << io::write<uint32>(position);
			packet.Finish();
		});
	}

	void Player::LeaveLoginQueue()
	{
		if (m_queuedCharacterGuid == 0)
		{
			return;
		}

		const uint64 characterGuid = std::exchange(m_queuedCharacterGuid, 0);
		m_queuePositionChanged.disconnect();
		m_queuePlaceReady.disconnect();
		m_shardService.CancelQueue(characterGuid);
	}

	PacketParseResult Player::OnLeaveLoginQueue(game::IncomingPacket &packet)
	{
		LeaveLoginQueue();
		return PacketParseResult::Pass;
	}

	void Player::SendWorldNotice()
	{
		if (!m_worldNotice)
		{
			return;
		}

		SendPacket([notice = *m_worldNotice](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::WorldNotice);
			packet << io::write<uint8>(notice);
			packet.Finish();
		});
		m_worldNotice.reset();
	}

	void Player::OnEnterMapFailed(const bool login)
	{
		if (login)
		{
			OnWorldJoinFailed(game::player_login_response::NoWorldServer);
		}
		else
		{
			OnWorldTransferAborted(game::transfer_abort_reason::NotFound);
		}
	}

	void Player::OnWorldDestroyed(World &world)
	{
		ReturnToCharacterSelection(game::player_login_response::ConnectionLost);
	}

	void Player::ReturnToCharacterSelection(const game::player_login_response::Type reason)
	{
		AbortShardChange();
		EnableProxyPackets(false);

		// A transfer may be waiting for the client to acknowledge the new map.
		m_newWorldAckHandler.Clear();
		m_world.reset();
		m_joiningWorld.reset();
		NotifyWorldNodeChanged(nullptr);
		m_entry.Reset();
		m_heldPackets.clear();
		m_heldPacketBytes = 0;
		m_pendingInstanceOverride.reset();
		m_joinedByInstanceOverride = false;

		// Whoever follows this character must not follow it into its next login.
		EndGhostLinksToMe();
		m_ghostTargetGuid = 0;

		// It did not leave on its own, so it need not wait in line to come back.
		if (m_characterData)
		{
			m_shardService.OnLeft(m_characterData->characterId, true);
		}
		m_isInGame = false;

		// Save action bar before clearing character data (under the class it currently belongs to)
		SaveActionButtonsIfPending();

		// Notify group that the player has disconnected from the world
		if (m_group && m_characterData)
		{
			m_group->NotifyMemberDisconnected(m_characterData->characterId);
		}

		// The character leaves the world with its node (friends and guild see it go offline)
		if (m_characterData)
		{
			m_modules.OnLeftWorld(*this);
		}

		// Clear in-world state so the client can re-enter char select
		SetCharacterData(std::nullopt);
		m_group.reset();
		m_inviterGuid = 0;

		EnableEnterWorldPacket(true);

		// Keep the realm connection alive and tell the client why it is out of the world
		m_connection->sendSinglePacket([reason](game::OutgoingPacket& outPacket)
		{
			outPacket.Start(game::realm_client_packet::EnterWorldFailed);
			outPacket << io::write<uint8>(reason);
			outPacket.Finish();
		});
	}

	void Player::NotifyWorldNodeChanged(World *worldNode)
	{
		m_worldDestroyed.disconnect();

		if (worldNode)
		{
			m_worldDestroyed = worldNode->destroyed.connect(this, &Player::OnWorldDestroyed);
		}
	}

	void Player::OnQueryCreature(uint64 entry)
	{
		DLOG("Querying for creature " << log_hex_digit(entry) << "...");

		const proto::UnitEntry *unit = m_project.units.getById(entry);
		if (unit == nullptr)
		{
			WLOG("Could not find creature entry " << log_hex_digit(entry));
			m_connection->sendSinglePacket([entry](game::OutgoingPacket &packet)
										   {
					packet.Start(game::realm_client_packet::CreatureQueryResult);
					packet
						<< io::write_packed_guid(entry)
						<< io::write<uint8>(false);
					packet.Finish(); });
			return;
		}

		m_connection->sendSinglePacket([unit, locale = m_locale](game::OutgoingPacket &packet)
									   {
				packet.Start(game::realm_client_packet::CreatureQueryResult);
				packet
					<< io::write_packed_guid(unit->id())
					<< io::write<uint8>(true)
					<< io::write_range(GetLocalizedString(unit->name(), unit->name_loc(), locale)) << io::write<uint8>(0)
					<< io::write_range(GetLocalizedString(unit->subname(), unit->subname_loc(), locale)) << io::write<uint8>(0)
					<< io::write_range(unit->stealth_alert_sound()) << io::write<uint8>(0);
				packet.Finish(); });
	}

	void Player::OnQueryQuest(uint64 entry)
	{
		DLOG("Querying for quest " << log_hex_digit(entry) << "...");

		// Check for existing quest entry
		const proto::QuestEntry *questEntry = m_project.quests.getById(entry);
		if (!questEntry)
		{
			m_connection->sendSinglePacket([entry](game::OutgoingPacket &packet)
										   {
					packet.Start(game::realm_client_packet::QuestQueryResult);
					packet
						<< io::write_packed_guid(entry)
						<< io::write<uint8>(false);
					packet.Finish(); });
			return;
		}

		// Map quest info (localized to the requesting client's locale, English fallback)
		QuestInfo quest;
		quest.id = questEntry->id();
		quest.title = GetLocalizedString(questEntry->name(), questEntry->name_loc(), m_locale);
		quest.description = GetLocalizedString(questEntry->detailstext(), questEntry->detailstext_loc(), m_locale);
		quest.summary = GetLocalizedString(questEntry->objectivestext(), questEntry->objectivestext_loc(), m_locale);

		quest.questLevel = questEntry->questlevel();
		quest.rewardMoney = questEntry->rewardmoney();
		quest.rewardXp = questEntry->rewardxp();
		quest.rewardClassXp = questEntry->rewardclassxp();
		quest.rewardSpellId = questEntry->rewardspell();
		quest.rewardEmoteId = questEntry->rewardemote();
		quest.requiredClasses = questEntry->requiredclasses();
		quest.flags = questEntry->flags();

		// Objective area for the client's minimap and world map (see quests.proto).
		if (questEntry->pointx() != 0.0f || questEntry->pointy() != 0.0f)
		{
			constexpr float defaultObjectiveAreaRadius = 30.0f;
			quest.hasObjectiveArea = true;
			quest.objectiveAreaMapId = questEntry->pointmapid();
			quest.objectiveAreaX = questEntry->pointx();
			quest.objectiveAreaZ = questEntry->pointy();
			quest.objectiveAreaRadius = questEntry->pointopt() != 0 ? static_cast<float>(questEntry->pointopt()) : defaultObjectiveAreaRadius;
		}

		for (const auto &requirement : questEntry->requirements())
		{
			// The author may override the generated objective wording per requirement; an
			// objective which is not completed by killing needs it (see quests.proto).
			String objectiveText = GetLocalizedString(requirement.text(), requirement.text_loc(), m_locale);

			if (requirement.itemid() != 0)
			{
				quest.requiredItems.emplace_back(requirement.itemid(), requirement.itemcount(), std::move(objectiveText));
			}
			else if (requirement.creatureid() != 0)
			{
				quest.requiredCreatures.emplace_back(requirement.creatureid(), requirement.creaturecount(), std::move(objectiveText));
			}
			else if (requirement.objectid() != 0)
			{
				quest.requiredObjects.emplace_back(requirement.objectid(), requirement.objectcount(), std::move(objectiveText));
			}
		}

		for (const auto &reward : questEntry->rewarditems())
		{
			quest.rewardItems.emplace_back(reward.itemid(), reward.count());
		}

		for (const auto &reward : questEntry->rewarditemschoice())
		{
			quest.optionalItems.emplace_back(reward.itemid(), reward.count());
		}

		m_connection->sendSinglePacket([entry, &quest](game::OutgoingPacket &packet)
									   {
				packet.Start(game::realm_client_packet::QuestQueryResult);
				packet
					<< io::write_packed_guid(entry)
					<< io::write<uint8>(true)
					<< quest;
				packet.Finish(); });
	}

	void Player::OnQueryItem(uint64 entry)
	{
		DLOG("Querying for item " << log_hex_digit(entry) << "...");

		const proto::ItemEntry *itemEntry = m_project.items.getById(entry);
		if (!itemEntry)
		{
			WLOG("Item with entry " << entry << " could not be found!");
			m_connection->sendSinglePacket([entry](game::OutgoingPacket &packet)
										   {
					packet.Start(game::realm_client_packet::ItemQueryResult);
					packet
						<< io::write_packed_guid(entry)
						<< io::write<uint8>(false);
					packet.Finish(); });
			return;
		}

		// Map item entry (localized to the requesting client's locale, English fallback)
		ItemInfo info;
		info.name = GetLocalizedString(itemEntry->name(), itemEntry->name_loc(), m_locale);
		info.description = GetLocalizedString(itemEntry->description(), itemEntry->description_loc(), m_locale);
		info.id = entry;
		info.itemClass = itemEntry->itemclass();
		info.itemSubclass = itemEntry->subclass();
		info.displayId = itemEntry->displayid();
		info.quality = itemEntry->quality();
		info.flags = itemEntry->flags();
		info.buyCount = itemEntry->buycount();
		info.buyPrice = itemEntry->buyprice();
		info.sellPrice = itemEntry->sellprice();
		info.inventoryType = itemEntry->inventorytype();
		info.allowedClasses = itemEntry->allowedclasses();
		info.allowedRaces = itemEntry->allowedraces();
		info.itemlevel = itemEntry->itemlevel();
		info.requiredlevel = itemEntry->requiredlevel();
		info.requiredskill = itemEntry->requiredskill();
		info.requiredskillrank = itemEntry->requiredskillrank();
		info.requiredspell = itemEntry->requiredspell();
		info.requiredrep = itemEntry->requiredrep();
		info.requiredreprank = itemEntry->requiredreprank();
		info.requiredcityrank = itemEntry->requiredcityrank();
		info.requiredrep = itemEntry->requiredrep();
		info.requiredreprank = itemEntry->requiredreprank();
		info.maxcount = itemEntry->maxcount();
		info.maxstack = itemEntry->maxstack();
		info.containerslots = itemEntry->containerslots();

		for (int i = 0; i < 10; ++i)
		{
			if (i >= itemEntry->stats_size())
			{
				info.stats[i].type = -1;
				info.stats[i].value = 0;
			}
			else
			{
				const auto &stat = itemEntry->stats(i);
				info.stats[i].type = stat.type();
				info.stats[i].value = stat.value();
			}
		}

		info.damage.type = itemEntry->damage().type();
		info.damage.min = itemEntry->damage().mindmg();
		info.damage.max = itemEntry->damage().maxdmg();
		info.attackTime = itemEntry->delay();

		for (int i = 0; i < 5; ++i)
		{
			if (i >= itemEntry->spells_size())
			{
				info.spells[i].spellId = -1;
				info.spells[i].triggertype = 0;
			}
			else
			{
				const auto &spell = itemEntry->spells(i);
				info.spells[i].spellId = spell.spell();
				info.spells[i].triggertype = spell.trigger();
			}
		}

		info.armor = itemEntry->armor();
		info.resistance[0] = itemEntry->holyres();
		info.resistance[1] = itemEntry->fireres();
		info.resistance[2] = itemEntry->natureres();
		info.resistance[3] = itemEntry->frostres();
		info.resistance[4] = itemEntry->shadowres();
		info.resistance[5] = itemEntry->arcaneres();
		info.ammotype = itemEntry->ammotype();

		info.bonding = itemEntry->bonding();
		info.lockid = itemEntry->lockid();
		info.sheath = itemEntry->sheath();
		info.randomproperty = itemEntry->randomproperty();
		info.randomsuffix = itemEntry->randomsuffix();
		info.block = itemEntry->block();
		info.itemset = itemEntry->itemset();
		info.material = itemEntry->material();
		info.maxdurability = itemEntry->durability();
		info.area = itemEntry->area();
		info.extraflags = itemEntry->extraflags();
		info.startquestid = itemEntry->questentry();
		info.skill = itemEntry->skill();

		// Set required proficiency - check item first, then fall back to subclass
		if (itemEntry->has_requiredproficiency() && itemEntry->requiredproficiency() > 0)
		{
			info.requiredProficiency = itemEntry->requiredproficiency();
		}
		else
		{
			// Look up subclass to get required proficiency
			const auto* subclass = m_project.itemSubclasses.getById(itemEntry->subclass());
			if (subclass && subclass->has_requiredproficiency())
			{
				info.requiredProficiency = subclass->requiredproficiency();
			}
			else
			{
				info.requiredProficiency = 0;
			}
		}

		m_connection->sendSinglePacket([entry, &info](game::OutgoingPacket &packet)
									   {
				packet.Start(game::realm_client_packet::ItemQueryResult);
				packet
					<< io::write_packed_guid(entry)
					<< io::write<uint8>(true)
					<< info;
				packet.Finish(); });
	}

	void Player::OnQueryObject(uint64 entry)
	{
		DLOG("Querying for object " << log_hex_digit(entry) << "...");

		const proto::ObjectEntry *object = m_project.objects.getById(entry);
		if (object == nullptr)
		{
			WLOG("Could not find object entry " << log_hex_digit(entry));
			m_connection->sendSinglePacket([entry](game::OutgoingPacket &packet)
										   {
					packet.Start(game::realm_client_packet::ObjectQueryResult);
					packet
						<< io::write_packed_guid(entry)
						<< io::write<uint8>(false);
					packet.Finish(); });
			return;
		}

		ObjectInfo info;
		info.id = entry;
		info.type = object->type();
		info.displayId = object->displayid();
		info.name = GetLocalizedString(object->name(), object->name_loc(), m_locale);
		for (int32 i = 0; i < 16; ++i)
		{
			info.data[i] = object->data_size() <= i ? 0 : object->data(i);
		}

		m_connection->sendSinglePacket([&info](game::OutgoingPacket &packet)
									   {
				packet.Start(game::realm_client_packet::ObjectQueryResult);
				packet
					<< io::write_packed_guid(info.id)
					<< io::write<uint8>(true)
					<< info;
				packet.Finish(); });
	}

	void Player::OnActionButtons(const ActionButtons &actionButtons)
	{
		m_actionButtons = actionButtons;

		m_connection->sendSinglePacket([&actionButtons](game::OutgoingPacket &packet)
									   {
				packet.Start(game::realm_client_packet::ActionButtons);
				packet << io::write_range(actionButtons);
				packet.Finish(); });
	}

	void Player::SaveActionButtonsIfPending()
	{
		if (m_characterData && m_pendingButtons)
		{
			m_database.asyncRequestKeyed(m_characterData->characterId, [](bool) {}, &IDatabase::SetCharacterActionButtons, m_characterData->characterId, m_actionButtonClassId, m_actionButtons);
			m_pendingButtons = false;
		}
	}

	void Player::SwitchActionBarClass(const uint32 newClassId)
	{
		if (!m_characterData || newClassId == m_actionButtonClassId)
		{
			return;
		}

		// Persist the outgoing class's bar before swapping, then forget it locally so the new class's
		// bar is not accidentally written under the old class id if the load fails.
		SaveActionButtonsIfPending();

		m_actionButtonClassId = newClassId;
		m_actionButtons = ActionButtons{};

		std::weak_ptr weakThis = shared_from_this();
		auto handler = [weakThis](const std::optional<ActionButtons> &actionButtons)
		{
			if (const auto strongThis = weakThis.lock())
			{
				strongThis->OnActionButtons(actionButtons.value_or(ActionButtons{}));
			}
		};

		m_database.asyncRequestKeyed(m_characterData->characterId, std::move(handler), &IDatabase::GetActionButtons, m_characterData->characterId, newClassId);
	}

	ActionButtons Player::BuildDefaultActionButtons(const uint32 classId) const
	{
		ActionButtons buttons{};

		const proto::ClassEntry* classEntry = m_project.classes.getById(classId);
		if (!classEntry)
		{
			return buttons;
		}

		const uint32 level = m_characterData ? m_characterData->level : 1;

		// Defaults only fill the main bar: the second bar is hidden until the player turns it on in
		// the interface options, so anything seeded there would be invisible.
		uint8 slot = 0;
		for (const auto& classSpell : classEntry->spells())
		{
			if (slot >= ActionButtonsPerBar)
			{
				break;
			}

			// Only spells the character actually has at this level (matches GrantClassSpells).
			if (classSpell.level() > level)
			{
				continue;
			}

			const proto::SpellEntry* spellEntry = m_project.spells.getById(classSpell.spell());
			if (!spellEntry || spellEntry->attributes_size() == 0)
			{
				continue;
			}

			// Place each non-passive, non-hidden ability on the bar (same rule as character creation).
			if (!IsActionBarAbility(*spellEntry))
			{
				continue;
			}

			buttons[slot++] = ActionButton{ static_cast<uint16>(classSpell.spell()), action_button_type::Spell };
		}

		// Racial abilities follow the class abilities, on every class's bar.
		if (m_characterData)
		{
			if (const proto::RaceEntry* raceEntry = m_project.races.getById(m_characterData->raceId))
			{
				for (const uint32 racialSpellId : raceEntry->racialspells())
				{
					if (slot >= ActionButtonsPerBar)
					{
						break;
					}

					const proto::SpellEntry* spellEntry = m_project.spells.getById(racialSpellId);
					if (spellEntry && IsActionBarAbility(*spellEntry))
					{
						buttons[slot++] = ActionButton{ static_cast<uint16>(racialSpellId), action_button_type::Spell };
					}
				}
			}
		}

		return buttons;
	}

	void Player::SeedDefaultActionButtons(const uint32 classId)
	{
		if (!m_characterData)
		{
			return;
		}

		// Persist the default bar for this class. If we are switching into it right now, the
		// subsequent SwitchActionBarClass load (queued after this write on the DB thread) picks up the
		// seeded layout and sends it to the client.
		const ActionButtons defaults = BuildDefaultActionButtons(classId);
		m_database.asyncRequestKeyed(m_characterData->characterId, [](bool) {}, &IDatabase::SetCharacterActionButtons, m_characterData->characterId, classId, defaults);
	}

	void Player::FetchCharacterLocationAsync(CharacterLocationAsyncCallback &&callback)
	{
		// Check if we are currently connected to a world node
		std::shared_ptr<World> world = m_world.lock();
		if (!world)
		{
			callback(false, 0, Vector3::Zero, Radian());
			return;
		}

		// Send a request to the world node to get the character's location data
		const uint64 ackId = m_callbackIdGenerator.GenerateId();
		ASSERT(!m_characterLocationCallbacks.contains(ackId));
		m_characterLocationCallbacks.emplace(ackId, std::move(callback));

		world->SendFetchLocationRequestAsync(m_characterData->characterId, ackId);
	}

	void Player::CharacterLocationResponseNotification(const bool succeeded, const uint64 ackId, const uint32 mapId, const Vector3 &position, const Radian &facing)
	{
		// Check if we have a callback
		const auto it = m_characterLocationCallbacks.find(ackId);
		if (it == m_characterLocationCallbacks.end())
		{
			ELOG("Received character location response for unknown ack id " << ackId);
			return;
		}

		// Execute callback
		it->second(succeeded, mapId, position, facing);
		m_characterLocationCallbacks.erase(it);
	}

	void Player::NotifyQuestData(uint32 questId, const QuestStatusData &questData)
	{
		if (!m_characterData)
		{
			return;
		}

		// Drop any previous representation of this quest so the cached state stays consistent.
		std::erase(m_characterData->rewardedQuestIds, questId);
		m_characterData->questStatus.erase(questId);
		m_characterData->repeatableQuestResets.erase(questId);

		if (questData.status == quest_status::Available)
		{
			// Quest was abandoned or a plain-repeatable quest became available again: no cached
			// state needs to be retained.
			return;
		}

		if (questData.status == quest_status::Rewarded)
		{
			if (questData.expiration > 0)
			{
				// Daily/weekly quest on cooldown until its reset time.
				m_characterData->repeatableQuestResets[questId] = questData.expiration;
			}
			else
			{
				m_characterData->rewardedQuestIds.push_back(questId);
			}
		}
		else
		{
			m_characterData->questStatus[questId] = questData;
		}
	}

	PacketParseResult Player::OnGroupUpdate(auth::IncomingPacket &packet)
	{
		std::vector<uint64> nearbyMembers;
		uint32 health, maxHealth, power, maxPower, mapId, zoneId;
		uint8 powerType, level;
		Vector3 location;

		if (!(packet >> io::read_container<uint8>(nearbyMembers) >> io::read<uint32>(health) >> io::read<uint32>(maxHealth) >> io::read<uint8>(powerType) >> io::read<uint32>(power) >> io::read<uint32>(maxPower) >> io::read<uint8>(level) >> io::read<uint32>(mapId) >> io::read<uint32>(zoneId) >> io::read<float>(location.x) >> io::read<float>(location.y) >> io::read<float>(location.z)))
		{
			return PacketParseResult::Disconnect;
		}

		// The world node reports every grouped or guilded character periodically. The position is
		// kept even without a group: guild mates read it for their world maps.
		m_characterData->hp = health;
		m_characterData->maxHp = maxHealth;
		m_characterData->powerType = powerType;

		switch (powerType)
		{
		case power_type::Mana:
			m_characterData->mana = power;
			m_characterData->maxMana = maxPower;
			break;
		case power_type::Rage:
			m_characterData->rage = power;
			m_characterData->maxRage = maxPower;
			break;
		case power_type::Energy:
			m_characterData->energy = power;
			m_characterData->maxEnergy = maxPower;
			break;
		}

		m_characterData->level = level;
		m_characterData->position = location;
		m_characterData->mapId = mapId;

		if (!m_group)
		{
			return PacketParseResult::Pass;
		}

		nearbyMembers.push_back(m_characterData->characterId);

		// Broadcast to far members
		m_group->BroadcastPacket([this](game::OutgoingPacket &packet, const Player& viewer)
								 { BuildPartyMemberStatsPacket(packet, group_update_flags::Full, viewer); }, &nearbyMembers, m_characterData->characterId);

		return PacketParseResult::Pass;
	}

	void Player::SendTeleportRequest(uint32 mapId, const Vector3 &position, const Radian &facing, const InstanceId &instanceId) const
	{
		const std::shared_ptr<World> world = GetOwningWorld();
		if (!world)
		{
			return;
		}

		// Send a request to the world node to teleport the character
		world->SendTeleportRequest(m_characterData->characterId, mapId, position, facing, instanceId);
	}

	void Player::SendPartyOperationResult(PartyOperation operation, PartyResult result, const String &playerName)
	{
		m_connection->sendSinglePacket([operation, result, playerName](game::OutgoingPacket &packet)
									   {
				packet.Start(game::realm_client_packet::PartyCommandResult);
				packet
					<< io::write<uint8>(operation)
					<< io::write_dynamic_range<uint8>(playerName)
					<< io::write<uint8>(result);
				packet.Finish(); });
	}

	void Player::RegisterPacketHandler(uint16 opCode, PacketHandler &&handler)
	{
		std::scoped_lock lock{m_packetHandlerMutex};

		const auto it = m_packetHandlers.find(opCode);
		if (it == m_packetHandlers.end())
		{
			m_packetHandlers.emplace(std::make_pair(opCode, std::forward<PacketHandler>(handler)));
		}
		else
		{
			it->second = std::forward<PacketHandler>(handler);
		}
	}

	void Player::ClearPacketHandler(const uint16 opCode)
	{
		std::scoped_lock lock{m_packetHandlerMutex};

		if (auto it = m_packetHandlers.find(opCode); it != m_packetHandlers.end())
		{
			m_packetHandlers.erase(it);
		}
	}

	void Player::SendShutdownCountdown(const uint32 seconds)
	{
		if (!m_connection)
		{
			return;
		}

		m_connection->sendSinglePacket([seconds](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::ShutdownCountdown);
			packet << io::write<uint32>(seconds);
			packet.Finish();
		});
	}

	PacketParseResult Player::OnGmShutdown(game::IncomingPacket &packet)
	{
		uint8 action = 0;
		uint32 delaySeconds = 0;
		if (!(packet >> io::read<uint8>(action) >> io::read<uint32>(delaySeconds)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!HasGMLevel(gm_level::Operator))
		{
			WLOG("Account " << GetAccountName() << " attempted to schedule a realm shutdown without operator rights");
			return PacketParseResult::Pass;
		}

		ShutdownManager* shutdown = GetManager().GetShutdownManager();
		if (!shutdown)
		{
			return PacketParseResult::Pass;
		}

		if (action == game::gm_shutdown_action::Cancel)
		{
			if (shutdown->Cancel())
			{
				ILOG("Account " << GetAccountName() << " cancelled the pending realm shutdown");
			}
			else if (shutdown->IsShuttingDown())
			{
				WLOG("Account " << GetAccountName() << " tried to cancel the realm shutdown, but the realm is already shutting down");
			}
			return PacketParseResult::Pass;
		}

		if (action != game::gm_shutdown_action::Start || delaySeconds > MaxShutdownDelaySeconds)
		{
			WLOG("Account " << GetAccountName() << " sent an invalid shutdown request (action " << static_cast<uint32>(action) << ", delay " << delaySeconds << ")");
			return PacketParseResult::Pass;
		}

		if (!shutdown->Schedule(delaySeconds))
		{
			WLOG("Account " << GetAccountName() << " tried to schedule a realm shutdown, but the realm is already shutting down");
			return PacketParseResult::Pass;
		}

		ILOG("Account " << GetAccountName() << " scheduled a realm shutdown in " << delaySeconds << " seconds");
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGmShardList(game::IncomingPacket &packet)
	{
		if (!HasGMLevel(gm_level::SeniorGm))
		{
			WLOG("Account " << GetAccountName() << " requested the shard list without sufficient rights");
			return PacketParseResult::Pass;
		}

		game::ShardListData list;
		list.own = m_instanceId;
		for (const ShardInfo& shard : m_shardService.GetDirectory().List())
		{
			const std::shared_ptr<World> node = m_worldManager.GetWorldById(shard.node);
			list.shards.push_back({ shard.id, shard.mapId, node ? node->GetWorldName() : String(), shard.state, shard.players, node && node->IsDirect() });
		}
		for (const auto& [mapId, length] : m_shardService.GetQueues())
		{
			list.queues.push_back({ mapId, length });
		}

		SendPacket([&list](game::OutgoingPacket& outPacket)
		{
			outPacket.Start(game::realm_client_packet::GmShardListResult);
			outPacket << list;
			outPacket.Finish();
		});
		return PacketParseResult::Pass;
	}

	void Player::SendClosingNotice(const ClosingNotice& notice)
	{
		using Kind = ClosingNotice::Kind;

		game::world_closing_notice::Type type = game::world_closing_notice::Countdown;
		String name;
		switch (notice.kind)
		{
		case Kind::Countdown:
			break;
		case Kind::SwitchFailed:
			type = game::world_closing_notice::SwitchFailed;
			break;
		case Kind::Reopened:
			type = game::world_closing_notice::StaysOpen;
			break;
		case Kind::GroupSwitches:
			type = game::world_closing_notice::GroupSwitches;
			if (const Player* other = m_manager.GetPlayerByCharacterGuid(notice.other))
			{
				name = other->GetCharacterName();
			}
			break;
		}
		SendWorldClosing(type, static_cast<uint32>(notice.remaining / constants::OneSecond), name);
	}

	void Player::SendWorldClosing(const uint8 type, const uint32 seconds, const String& name)
	{
		m_isClosingShown = type != game::world_closing_notice::StaysOpen && type != game::world_closing_notice::Ended;
		SendPacket([type, seconds, &name](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::WorldClosing);
			packet << io::write<uint8>(type) << io::write<uint32>(seconds) << io::write_dynamic_range<uint8>(name);
			packet.Finish();
		});
	}

	void Player::SendClosingState()
	{
		if (const std::optional<GameTime> remaining = m_shardService.GetClosingTime(m_characterData->characterId))
		{
			SendWorldClosing(game::world_closing_notice::Countdown, static_cast<uint32>(*remaining / constants::OneSecond), {});
		}
		else if (m_isClosingShown)
		{
			SendWorldClosing(game::world_closing_notice::Ended, 0, {});
		}
	}

	PacketParseResult Player::OnSwitchWorldNow(game::IncomingPacket&)
	{
		if (m_characterData && m_isInGame && !m_shardService.SwitchNow(m_characterData->characterId) &&
			!m_shardService.IsMoving(m_characterData->characterId))
		{
			SendClosingState();
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGmShardClose(game::IncomingPacket &packet)
	{
		String prefix;
		uint32 seconds = 0;
		if (!(packet >> io::read_container<uint8>(prefix) >> io::read<uint32>(seconds)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!HasGMLevel(gm_level::SeniorGm))
		{
			WLOG("Account " << GetAccountName() << " tried to close a shard without sufficient rights");
			return PacketParseResult::Pass;
		}

		const InstanceId shardId = m_shardService.GetDirectory().FindByPrefix(prefix);
		const GameTime countdown = seconds > 0 ? constants::OneSecond * seconds : m_shardService.GetLimits().closeCountdown;
		const auto refusal = m_shardService.CloseShard(shardId, countdown);
		SendSystemMessage(refusal ? DescribeRefusal(*refusal) + "." : "The shard closes in " + std::to_string(countdown / constants::OneSecond) + " seconds.");
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGmShardDrain(game::IncomingPacket &packet)
	{
		String prefix;
		if (!(packet >> io::read_container<uint8>(prefix)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!HasGMLevel(gm_level::SeniorGm))
		{
			WLOG("Account " << GetAccountName() << " tried to drain a shard without sufficient rights");
			return PacketParseResult::Pass;
		}

		const InstanceId shardId = m_shardService.GetDirectory().FindByPrefix(prefix);
		if (shardId.is_nil() || !m_shardService.Drain(shardId))
		{
			SendSystemMessage("No shard, or more than one, has an id that starts with '" + prefix + "'.");
			return PacketParseResult::Pass;
		}

		ILOG("Account " << GetAccountName() << " drains shard " << shardId);
		SendSystemMessage("The shard takes no new players and closes once it is empty.");
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGmNodeList(game::IncomingPacket &packet)
	{
		if (!HasGMLevel(gm_level::SeniorGm))
		{
			WLOG("Account " << GetAccountName() << " requested the node list without sufficient rights");
			return PacketParseResult::Pass;
		}

		const ClusterInfo cluster = m_shardService.GetDirectory().Describe();
		game::NodeListData list;
		for (const NodeInfo& info : cluster.nodes)
		{
			const std::shared_ptr<World> world = m_worldManager.GetWorldById(info.id);
			game::NodeListData::Node node{ world ? world->GetWorldName() : String(), info.isRetiring, info.players, info.playerCapacity, info.shards };
			for (const DungeonInfo& dungeon : cluster.dungeons)
			{
				if (dungeon.node == info.id)
				{
					node.dungeons.push_back({ dungeon.id, dungeon.mapId, dungeon.players });
				}
			}
			list.nodes.push_back(std::move(node));
		}

		SendPacket([&list](game::OutgoingPacket& outPacket)
		{
			outPacket.Start(game::realm_client_packet::GmNodeListResult);
			outPacket << list;
			outPacket.Finish();
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGmNodeRetire(game::IncomingPacket &packet)
	{
		String name;
		uint32 seconds = 0;
		if (!(packet >> io::read_container<uint8>(name) >> io::read<uint32>(seconds)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!HasGMLevel(gm_level::SeniorGm))
		{
			WLOG("Account " << GetAccountName() << " tried to retire a world node without sufficient rights");
			return PacketParseResult::Pass;
		}

		const std::shared_ptr<World> world = m_worldManager.GetWorldByName(name);
		const GameTime countdown = seconds > 0 ? constants::OneSecond * seconds : m_shardService.GetLimits().closeCountdown;
		const auto result = m_shardService.RetireNode(world ? world->GetNodeId() : 0, countdown);
		if (const auto* refusal = std::get_if<RetireRefusal>(&result))
		{
			SendSystemMessage(DescribeRefusal(*refusal) + ".");
			return PacketParseResult::Pass;
		}

		ILOG("Account " << GetAccountName() << " retires world node " << name);
		const RetirePlan& plan = std::get<RetirePlan>(result);
		SendSystemMessage("The node retires: " + std::to_string(plan.players) + " players leave within " + std::to_string(countdown / constants::OneSecond) +
			" seconds, " + std::to_string(plan.newShards) + " new shards open for them.");
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGmNodeRetireCancel(game::IncomingPacket &packet)
	{
		String name;
		if (!(packet >> io::read_container<uint8>(name)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!HasGMLevel(gm_level::SeniorGm))
		{
			WLOG("Account " << GetAccountName() << " tried to keep a world node without sufficient rights");
			return PacketParseResult::Pass;
		}

		const std::shared_ptr<World> world = m_worldManager.GetWorldByName(name);
		if (!world || !m_shardService.CancelRetiring(world->GetNodeId()))
		{
			SendSystemMessage("No such node is retiring, or it is shutting down already.");
			return PacketParseResult::Pass;
		}

		ILOG("Account " << GetAccountName() << " keeps world node " << name);
		SendSystemMessage("The node stays. Shards that are closing already do close.");
		return PacketParseResult::Pass;
	}

	PacketParseResult Player::OnGmShardGoto(game::IncomingPacket &packet)
	{
		String prefix;
		if (!(packet >> io::read_container<uint8>(prefix)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!HasGMLevel(gm_level::SeniorGm))
		{
			WLOG("Account " << GetAccountName() << " tried to change the shard without sufficient rights");
			return PacketParseResult::Pass;
		}

		if (!m_characterData || !m_isInGame)
		{
			return PacketParseResult::Pass;
		}

		const InstanceId shardId = m_shardService.GetDirectory().FindByPrefix(prefix);
		if (shardId.is_nil())
		{
			SendSystemMessage("No shard, or more than one, has an id that starts with '" + prefix + "'.");
			return PacketParseResult::Pass;
		}

		if (shardId == m_instanceId)
		{
			SendSystemMessage("You are already in this shard.");
			return PacketParseResult::Pass;
		}

		const uint64 characterGuid = m_characterData->characterId;
		const std::optional<ShardDirectory::Location> location = m_shardService.GetDirectory().Locate(shardId);
		const std::shared_ptr<World> world = m_world.lock();
		if (world && location->mapId == m_characterData->mapId &&
			CanChangeShardSeamlessly(m_worldManager.GetWorldById(location->node).get()) &&
			m_shardService.OrderMove(characterGuid, shardId))
		{
			world->RequestShardMove(characterGuid, shardId, auth::shard_move_mode::SeamlessNow);
			return PacketParseResult::Pass;
		}

		GotoShardWithLoadingScreen(shardId);
		return PacketParseResult::Pass;
	}

	void Player::GotoShardWithLoadingScreen(const InstanceId& shardId)
	{
		// The world node knows the exact position. The shard may be gone by the time it answers.
		FetchCharacterLocationAsync([weakThis = weak_from_this(), shardId](const bool succeeded, const uint32 mapId, const Vector3 position, const Radian facing)
		{
			const auto strongThis = weakThis.lock();
			if (!strongThis || !strongThis->HasCharacterGuid())
			{
				return;
			}

			const std::optional<ShardInfo> shard = strongThis->m_shardService.GetDirectory().Find(shardId);
			if (!succeeded || !shard)
			{
				strongThis->SendSystemMessage("Changing the shard failed.");
				return;
			}

			// A position is only good for the map it is on.
			if (shard->mapId != mapId)
			{
				strongThis->SendSystemMessage("This shard belongs to map " + std::to_string(shard->mapId) + ". Go to that map first.");
				return;
			}

			strongThis->TeleportIntoInstance(mapId, position, facing, shardId);
		});
	}

	void Player::SendMessageOfTheDay(const std::string &motd)
	{
		ASSERT(m_characterData);

		SendPacket([&motd](game::OutgoingPacket &packet)
				   {
				packet.Start(game::realm_client_packet::MessageOfTheDay);
				packet << io::write_dynamic_range<uint16>(motd);
				packet.Finish(); });
	}

	void Player::HandleCharacterGroupOnDelete(uint64 charGuid)
	{
		// Load character data to find their groupId, then clean up directly in the DB.
		// We cannot rely on ms_groupsById because the group may not be in memory if all
		// members are currently offline.
		std::weak_ptr weakThis{shared_from_this()};
		auto handler = [weakThis, charGuid](const std::optional<CharacterData> &characterData)
		{
			const auto strongThis = weakThis.lock();
			if (!strongThis)
			{
				return;
			}

			if (!characterData || characterData->groupId == 0)
			{
				// Character is not in a group, nothing to do
				return;
			}

			const uint64 groupId = characterData->groupId;

			// If the group is live in memory AND fully loaded, use the group object so
			// members get notified. A group can be present in ms_groupsById while its
			// data is still being loaded asynchronously (Preload/CreateFromDatabase), in
			// which case m_leaderGUID is still 0 and the group operations would assert.
			// In that case we fall through to the DB-based path below.
			auto groupIt = PlayerGroup::ms_groupsById.find(groupId);
			if (groupIt != PlayerGroup::ms_groupsById.end() && groupIt->second->IsLoaded())
			{
				std::shared_ptr<PlayerGroup> group = groupIt->second;
				if (group->GetLeader() == charGuid)
				{
					DLOG("Deleting leader " << charGuid << " of live group " << groupId << " — disbanding.");
					group->Disband(false);
				}
				else
				{
					DLOG("Removing deleted character " << charGuid << " from live group " << groupId);
					group->RemoveMember(charGuid);
				}
				return;
			}

			// Group is not in memory (all members offline). Load from DB to determine
			// whether the deleted character was the leader, then update the DB directly.
			strongThis->m_database.asyncRequestKeyed(groupId, 
				[weakThis2 = std::weak_ptr(strongThis), charGuid, groupId](const std::optional<GroupData> &groupData)
				{
					const auto s = weakThis2.lock();
					if (!s) return;

					if (!groupData)
					{
						WLOG("Could not load group " << groupId << " from DB while cleaning up deleted character " << charGuid);
						return;
					}

					if (groupData->leaderGuid == charGuid)
					{
						// The deleted character was the leader — disband the whole group.
						DLOG("Deleted character " << charGuid << " was leader of offline group " << groupId << " — disbanding.");
						s->m_database.asyncRequestKeyed<void>(groupId, 
							[groupId](auto &&db) { db->DisbandGroup(groupId); },
							[groupId](bool ok)
							{
								if (!ok) ELOG("Failed to disband group " << groupId << " after leader deletion");
							});
					}
					else
					{
						// Regular member — just remove from group.
						DLOG("Removing deleted character " << charGuid << " from offline group " << groupId);
						s->m_database.asyncRequestKeyed<void>(groupId, 
							[groupId, charGuid](auto &&db) { db->RemoveGroupMember(groupId, charGuid); },
							[groupId, charGuid](bool ok)
							{
								if (!ok) ELOG("Failed to remove character " << charGuid << " from group " << groupId << " after deletion");
							});
					}
				},
				&IDatabase::LoadGroup, groupId);
		};

		// Request character data to get their groupId
		m_database.asyncRequestKeyed(charGuid, std::move(handler), &IDatabase::CharacterEnterWorld, charGuid, m_accountId);
	}

	void Player::SendSubsystemStatus(const SubsystemStatusList& entries)
	{
		if (entries.empty())
		{
			return;
		}

		SendPacket([&entries](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::SubsystemStatus);
			packet << io::write<uint8>(entries.size());
			for (const auto& [id, status] : entries)
			{
				packet << io::write<uint8>(id) << io::write<uint8>(status);
			}
			packet.Finish();
		});
	}

	void Player::SendFullSubsystemStatus()
	{
		const auto world = m_world.lock();
		SendSubsystemStatus(GetManager().GetSubsystemTable().Compose(world ? &world->GetSubsystemStatus() : nullptr));
	}

	bool Player::IsSubsystemAvailable(const game::Subsystem subsystem) const
	{
		const auto world = m_world.lock();
		return GetManager().GetSubsystemTable().IsAvailable(subsystem, world ? &world->GetSubsystemStatus() : nullptr);
	}

}
