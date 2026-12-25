// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_module.h"

#include "messaging/message_bus.h"
#include "sessions/follow_links.h"
#include "sessions/session_messages.h"

namespace mmo
{
	class PlayerManager;

	/// Brings game masters and players together: following a player into every instance it enters, going to a player and
	/// summoning one. The other player may be on another worker, so it is found through the directory and reached by messages.
	class ObserverModule final : public RealmModule
	{
	public:
		/// @param links Filled by this module. The sessions read it when they enter a map.
		explicit ObserverModule(MessageBus& bus, PlayerManager& playerManager, WorldManager& worldManager, AsyncDatabase& database, FollowLinks& links);

	public:
		[[nodiscard]] const char* GetName() const override { return "Observer"; }

		void RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers) override;

		/// Everybody who follows the character comes along. One can be followed while still on the loading screen of the login.
		void OnEnteredWorld(Player& player) override { ReportArrival(player); }
		void OnWorldChanged(Player& player, World& world) override { ReportArrival(player); }

		/// A link ends when either of the two logs out, or does not get into the world.
		void OnLeftWorld(Player& player) override { EndLinks(player.GetCharacterGuid()); }
		void OnLoadingAborted(Player& player, const uint64 characterGuid) override { EndLinks(characterGuid); }

	private:
#ifdef MMO_WITH_DEV_COMMANDS
		PacketParseResult OnFollow(Player& player, game::IncomingPacket& packet);
		PacketParseResult OnGoToPlayer(Player& player, game::IncomingPacket& packet);
		PacketParseResult OnSummon(Player& player, game::IncomingPacket& packet);

		/// Looks somebody up by name.
		/// @param completed Called with the game master who asked, if it still plays the same character. Not called without
		///        an answer of the directory: the game master is told so.
		void Find(const Player& player, const String& name, std::function<void(Player& player, const CharacterFound& found)> completed);

		void Follow(Player& player, uint64 target, WorkerId worker, const String& name);

		/// Summons a character that is not online: it is moved in the database, after its world node saved it.
		void SummonOffline(const Player& player, const String& name, const CharacterPlace& place);
#endif

		/// Teleports a character next to another one, into the same instance.
		void GoTo(const Player& player, uint64 target, WorkerId worker);

		void OnFollowCharacter(WorkerId worker, const FollowCharacter& message);
		void OnFollowedPlace(WorkerId worker, const FollowedPlace& message);
		void OnFollowedLeft(WorkerId worker, const FollowedLeft& message);
		void OnAskWhereabouts(uint64 character, const std::function<void(Whereabouts)>& answer) const;

		/// Tells everybody who follows a character where it is now.
		void ReportArrival(const Player& player);

		void EndLinks(uint64 character);
		void StopFollowing(uint64 follower);

		/// Finds the player who has a session of a character, or nullptr if that session is over.
		[[nodiscard]] Player* FindPlayer(uint64 character, uint64 session) const;

		/// Tells a game master something. Ignored if it is gone.
		void Tell(uint64 character, uint64 session, const String& text) const;

	private:
		MessageBus& m_bus;
		PlayerManager& m_playerManager;
		WorldManager& m_worldManager;
		AsyncDatabase& m_database;
		FollowLinks& m_links;
	};
}
