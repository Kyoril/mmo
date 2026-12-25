// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "observer_module.h"

#include "database.h"
#include "sessions/player_manager.h"
#include "services/directory/directory_messages.h"
#include "sessions/world_manager.h"

#include "base/utilities.h"
#include "game/gm_level.h"
#include "log/default_log_levels.h"

#include <utility>

namespace mmo
{
	namespace
	{
		constexpr Endpoint Directory = Endpoint::Service(ServiceId::Directory);

		void Teleport(Player& player, const CharacterPlace& place)
		{
			player.TeleportIntoInstance(place.map, Vector3(place.x, place.y, place.z), Radian(place.facing), place.instance);
		}

		/// Asks the world node of a player where it is.
		/// @param completed Not called if the node goes meanwhile.
		void Locate(Player& player, std::function<void(const std::optional<CharacterPlace>& place)> completed)
		{
			player.FetchCharacterLocationAsync([weakPlayer = player.weak_from_this(), completed = std::move(completed)](const bool succeeded, const uint32 mapId, const Vector3 position, const Radian facing)
			{
				const std::shared_ptr<Player> located = weakPlayer.lock();
				if (!succeeded || !located || !located->HasCharacterGuid())
				{
					completed(std::nullopt);
					return;
				}

				// The character may have changed maps since the node answered. Its instance is only valid on the map
				// it is on, so it is used only while both still agree.
				const bool isStillThere = located->GetCharacterData().mapId == mapId;
				completed(CharacterPlace{ mapId, position.x, position.y, position.z, facing.GetValueRadians(), isStillThere ? located->GetWorldInstanceId() : InstanceId() });
			});
		}
	}

	ObserverModule::ObserverModule(MessageBus& bus, PlayerManager& playerManager, WorldManager& worldManager, AsyncDatabase& database, FollowLinks& links)
		: m_bus(bus)
		, m_playerManager(playerManager)
		, m_worldManager(worldManager)
		, m_database(database)
		, m_links(links)
	{
		bus.Handle<FollowCharacter>(bus.GetWorker(), [this](const Endpoint sender, const FollowCharacter& message) { OnFollowCharacter(sender.GetWorker(), message); });
		bus.Handle<FollowedPlace>(bus.GetWorker(), [this](const Endpoint sender, const FollowedPlace& message) { OnFollowedPlace(sender.GetWorker(), message); });
		bus.Handle<FollowedLeft>(bus.GetWorker(), [this](const Endpoint sender, const FollowedLeft& message) { OnFollowedLeft(sender.GetWorker(), message); });
		bus.Handle<SummonCharacter>(bus.GetWorker(), [this](Endpoint, const SummonCharacter& message)
		{
			if (Player* const player = m_playerManager.GetPlayerByCharacterGuid(message.character))
			{
				Teleport(*player, message.place);
			}
		});
		bus.Answer<AskWhereabouts>(bus.GetWorker(), [this](Endpoint, const AskWhereabouts& request, const std::function<void(Whereabouts)>& answer) { OnAskWhereabouts(request.character, answer); });
	}

	void ObserverModule::RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers)
	{
#ifdef MMO_WITH_DEV_COMMANDS
		const auto add = [this, &player, &handlers](const uint16 opCode, const uint8 gmLevel, PacketParseResult(ObserverModule::*handler)(Player&, game::IncomingPacket&))
		{
			handlers += player.RegisterAutoPacketHandler(opCode, [this, &player, gmLevel, handler](game::IncomingPacket& packet)
			{
				if (!player.HasCharacterGuid())
				{
					return PacketParseResult::Disconnect;
				}

				if (!player.HasGMLevel(gmLevel))
				{
					WLOG("Player " << player.GetCharacterName() << " attempted to use a GM command without sufficient privileges");
					return PacketParseResult::Pass;
				}

				return (this->*handler)(player, packet);
			});
		};
		add(game::client_realm_packet::CheatGhost, gm_level::Gm, &ObserverModule::OnFollow);
		add(game::client_realm_packet::CheatTeleportToPlayer, gm_level::Gm, &ObserverModule::OnGoToPlayer);
		add(game::client_realm_packet::CheatSummon, gm_level::SeniorGm, &ObserverModule::OnSummon);
#endif
	}

	void ObserverModule::ReportArrival(const Player& player)
	{
		if (player.GetWorldInstanceId().is_nil())
		{
			return;
		}

		const uint64 character = player.GetCharacterGuid();
		for (const auto& [follower, worker] : m_links.GetFollowers(character))
		{
			m_bus.Send(m_bus.GetWorker(), Endpoint::Worker(worker), FollowedPlace{ follower, character, player.GetCharacterData().mapId, player.GetWorldInstanceId() });
		}
	}

	void ObserverModule::EndLinks(const uint64 character)
	{
		StopFollowing(character);
		for (const auto& [follower, worker] : m_links.TakeFollowers(character))
		{
			m_bus.Send(m_bus.GetWorker(), Endpoint::Worker(worker), FollowedLeft{ follower, character });
		}
	}

#ifdef MMO_WITH_DEV_COMMANDS
	PacketParseResult ObserverModule::OnFollow(Player& player, game::IncomingPacket& packet)
	{
		String name;
		if (!(packet >> io::read_container<uint8>(name)))
		{
			return PacketParseResult::Disconnect;
		}

		// No name: cancel the current link.
		if (name.empty())
		{
			const FollowLinks::Followed* const followed = m_links.GetFollowed(player.GetCharacterGuid());
			player.SendSystemMessage(followed ? "You are no longer ghosting " + followed->name + "." : String("You are not ghosting anyone."));
			StopFollowing(player.GetCharacterGuid());
			return PacketParseResult::Pass;
		}

		Find(player, name, [this, name](Player& follower, const CharacterFound& found)
		{
			if (!found.isOnline)
			{
				follower.SendSystemMessage("No player named " + name + " is online.");
			}
			else if (found.character == follower.GetCharacterGuid())
			{
				follower.SendSystemMessage("You cannot ghost yourself.");
			}
			else
			{
				Follow(follower, found.character, found.worker, name);
			}
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult ObserverModule::OnGoToPlayer(Player& player, game::IncomingPacket& packet)
	{
		String name;
		if (!(packet >> io::read_container<uint8>(name)))
		{
			return PacketParseResult::Disconnect;
		}

		Find(player, name, [this, name](Player& visitor, const CharacterFound& found)
		{
			if (found.isOnline)
			{
				GoTo(visitor, found.character, found.worker);
				return;
			}

			// To the place where the character logged out.
			m_database.asyncRequest([this, name, character = visitor.GetCharacterGuid(), session = visitor.GetSessionId()](const std::optional<CharacterLocationData>& result)
			{
				if (!result)
				{
					WLOG("Failed to teleport to player because no character named '" << name << "' exists!");
				}
				else if (Player* const teleported = FindPlayer(character, session))
				{
					teleported->TeleportIntoInstance(result->map, result->position, result->facing, InstanceId());
				}
			}, &IDatabase::GetCharacterLocationDataByName, name);
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult ObserverModule::OnSummon(Player& player, game::IncomingPacket& packet)
	{
		String name;
		if (!(packet >> io::read_container<uint8>(name)))
		{
			return PacketParseResult::Disconnect;
		}

		Locate(player, [this, name, character = player.GetCharacterGuid(), session = player.GetSessionId()](const std::optional<CharacterPlace>& place)
		{
			const Player* const summoner = FindPlayer(character, session);
			if (!place || !summoner)
			{
				return;
			}

			Find(*summoner, name, [this, name, place = *place](Player& finder, const CharacterFound& found)
			{
				if (found.isOnline)
				{
					m_bus.Send(m_bus.GetWorker(), Endpoint::Worker(found.worker), SummonCharacter{ found.character, place });
				}
				else
				{
					SummonOffline(finder, name, place);
				}
			});
		});
		return PacketParseResult::Pass;
	}

	void ObserverModule::Find(const Player& player, const String& name, std::function<void(Player& player, const CharacterFound& found)> completed)
	{
		m_bus.Request(m_bus.GetWorker(), Directory, FindCharacter{ name },
			[this, name, character = player.GetCharacterGuid(), session = player.GetSessionId(), completed = std::move(completed)](const std::optional<CharacterFound>& found)
			{
				if (!found)
				{
					Tell(character, session, "Could not look up " + name + ". Please try again.");
				}
				else if (Player* const asking = FindPlayer(character, session))
				{
					completed(*asking, *found);
				}
			});
	}

	void ObserverModule::Follow(Player& player, const uint64 target, const WorkerId worker, const String& name)
	{
		const uint64 follower = player.GetCharacterGuid();
		if (const auto previous = m_links.Follow(follower, { target, worker, name }))
		{
			m_bus.Send(m_bus.GetWorker(), Endpoint::Worker(previous->worker), FollowCharacter{ follower, previous->character, false });
		}

		// The answer brings the follower to the target, unless they share an instance already.
		m_bus.Send(m_bus.GetWorker(), Endpoint::Worker(worker), FollowCharacter{ follower, target, true });
		player.SendSystemMessage("You are now ghosting " + name + ". You follow them into every instance they enter until one of you logs out or you type 'ghost'.");
	}

	void ObserverModule::SummonOffline(const Player& player, const String& name, const CharacterPlace& place)
	{
		m_database.asyncRequest([this, name, place, character = player.GetCharacterGuid(), session = player.GetSessionId()](const std::optional<DatabaseId>& found)
		{
			if (!found)
			{
				WLOG("Failed to summon player '" << name << "' in database because no such character exists");
				Tell(character, session, "No player named " + name + " exists.");
				return;
			}

			CharacterClaims& claims = m_worldManager.GetCharacterClaims();
			const uint64 summoned = *found;
			claims.Claim(summoned, [this, &claims, name, place, summoned, character, session](const std::optional<uint64> claim)
			{
				if (!claim)
				{
					Tell(character, session, "Could not summon " + name + ". Please try again.");
					return;
				}

				m_database.asyncRequestKeyed(summoned, [&claims, summoned, claim = *claim](bool) { claims.EndUse(summoned, claim); },
					&IDatabase::TeleportCharacterByName, name, place.map, Vector3(place.x, place.y, place.z), Radian(place.facing));
			});
		}, &IDatabase::GetCharacterIdByName, name);
	}
#endif

	void ObserverModule::GoTo(const Player& player, const uint64 target, const WorkerId worker)
	{
		m_bus.Request(m_bus.GetWorker(), Endpoint::Worker(worker), AskWhereabouts{ target },
			[this, target, character = player.GetCharacterGuid(), session = player.GetSessionId()](const std::optional<Whereabouts>& answer)
			{
				if (!answer || !answer->isKnown)
				{
					WLOG("Character " << log_hex_digit(character) << " cannot go to " << log_hex_digit(target) << ": it is not in the world at the moment");
				}
				else if (Player* const visitor = FindPlayer(character, session))
				{
					Teleport(*visitor, answer->place);
				}
			});
	}

	void ObserverModule::OnFollowCharacter(const WorkerId worker, const FollowCharacter& message)
	{
		if (!message.isFollowing)
		{
			m_links.RemoveFollower(message.target, message.follower, worker);
			return;
		}

		const Player* const target = m_playerManager.GetPlayerByCharacterGuid(message.target);
		if (!target)
		{
			m_bus.Send(m_bus.GetWorker(), Endpoint::Worker(worker), FollowedLeft{ message.follower, message.target });
			return;
		}

		// On a loading screen the last instance is not where the target is, and may even be that of another character.
		m_links.AddFollower(message.target, message.follower, worker);
		m_bus.Send(m_bus.GetWorker(), Endpoint::Worker(worker), FollowedPlace{ message.follower, message.target, target->GetCharacterData().mapId, target->GetWorld() ? target->GetWorldInstanceId() : InstanceId() });
	}

	void ObserverModule::OnFollowedPlace(const WorkerId worker, const FollowedPlace& message)
	{
		if (!m_links.SetPlace(message.follower, message.target, worker, message.map, message.instance) || message.instance.is_nil())
		{
			return;
		}

		// Already there (following each other, or gone in by hand): nothing to do.
		const Player* const follower = m_playerManager.GetPlayerByCharacterGuid(message.follower);
		if (follower && follower->GetWorldInstanceId() != message.instance)
		{
			GoTo(*follower, message.target, worker);
		}
	}

	void ObserverModule::OnFollowedLeft(const WorkerId worker, const FollowedLeft& message)
	{
		if (!m_links.IsFollowing(message.follower, message.target, worker))
		{
			return;
		}

		if (Player* const follower = m_playerManager.GetPlayerByCharacterGuid(message.follower))
		{
			follower->SendSystemMessage(m_links.GetFollowed(message.follower)->name + " logged out. You are no longer ghosting them.");
		}
		m_links.Stop(message.follower);
	}

	void ObserverModule::OnAskWhereabouts(const uint64 character, const std::function<void(Whereabouts)>& answer) const
	{
		Player* const player = m_playerManager.GetPlayerByCharacterGuid(character);
		if (!player)
		{
			answer({});
			return;
		}

		Locate(*player, [answer](const std::optional<CharacterPlace>& place) { answer({ place.has_value(), place.value_or(CharacterPlace()) }); });
	}

	void ObserverModule::StopFollowing(const uint64 follower)
	{
		if (const auto followed = m_links.Stop(follower))
		{
			m_bus.Send(m_bus.GetWorker(), Endpoint::Worker(followed->worker), FollowCharacter{ follower, followed->character, false });
		}
	}

	Player* ObserverModule::FindPlayer(const uint64 character, const uint64 session) const
	{
		Player* const player = m_playerManager.GetPlayerByCharacterGuid(character);
		return player && player->GetSessionId() == session ? player : nullptr;
	}

	void ObserverModule::Tell(const uint64 character, const uint64 session, const String& text) const
	{
		if (Player* const player = FindPlayer(character, session))
		{
			player->SendSystemMessage(text);
		}
	}
}
