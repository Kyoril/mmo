// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "auth_protocol/auth_connector.h"
#include "auth_protocol/srp_client.h"
#include "base/signal.h"
#include "game/game.h"

#include <map>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace mmo
{
	class GamePlayerS;
	class TimerQueue;
	struct CharacterData;

	namespace proto
	{
		class Project;
	}

	/// Plays a world node: talks to the realm like one, but simulates nothing. It announces no public address, so
	/// all traffic of its players runs through the realm.
	class LoadNode final
		: public auth::Connector
		, public auth::IConnectorListener
	{
	public:
		/// The node is authenticated and has announced its maps.
		signal<void()> ready;

		/// The link to the realm is gone or was never made. Contains the reason.
		signal<void(const String&)> failed;

		/// The realm has confirmed a save. Contains how long that took.
		signal<void(GameTime)> saveConfirmed;

		/// The realm could not carry out a save.
		signal<void()> saveFailed;

	public:
		/// @param passwordHash SHA1 of "NAME:PASSWORD".
		/// @param maps The maps the node offers.
		/// @param capacity How many players it offers to carry.
		explicit LoadNode(asio::io_service& ioService, TimerQueue& timerQueue, const proto::Project& project, String name, const SHA1Hash& passwordHash, std::vector<uint32> maps, uint32 capacity);
		~LoadNode() override;

	public:
		/// Connects to the realm and logs in.
		void Connect(const String& host, uint16 port);

		/// Whether the character is on this node.
		[[nodiscard]] bool HasCharacter(uint64 guid) const { return m_characters.contains(guid); }

		/// Whether the character is on this node and in a group.
		[[nodiscard]] bool IsGrouped(uint64 guid) const;

		/// Saves a character with its items, as nodes do every minute.
		void Save(uint64 guid);

		/// Reports a character's health and position to its group.
		void SendGroupUpdate(uint64 guid);

		/// Sends a character to another map.
		void RequestMapChange(uint64 guid, uint32 mapId);

		/// Gets the map a character is on.
		[[nodiscard]] uint32 GetMapOf(uint64 guid) const;

		/// Gets the number of saves the realm has not confirmed yet.
		[[nodiscard]] size_t GetPendingSaves() const { return m_pendingSaves.size(); }

		/// Forgets the saves that are not confirmed.
		void ForgetPendingSaves() { m_pendingSaves.clear(); }

		/// Gets how often the realm sent orders the tool does not carry out, by op code.
		[[nodiscard]] const std::map<uint8, uint64>& GetIgnoredOrders() const { return m_ignoredOrders; }

	public:
		/// @copydoc IConnectorListener::connectionEstablished
		bool connectionEstablished(bool success) override;

		/// @copydoc IConnectionListener::connectionLost
		void connectionLost() override;

		/// @copydoc IConnectionListener::connectionMalformedPacket
		void connectionMalformedPacket() override;

		/// @copydoc IConnectionListener::connectionPacketReceived
		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override;

	private:
		struct Character
		{
			std::unique_ptr<CharacterData> data;
			GameTime joined = 0;
		};

		struct Instance
		{
			uint32 mapId = 0;
			uint32 players = 0;

			/// The realm wants it gone as soon as nobody is inside.
			bool isEnding = false;
		};

	private:
		PacketParseResult OnLogonChallenge(auth::IncomingPacket& packet);
		PacketParseResult OnLogonProof(auth::IncomingPacket& packet);
		PacketParseResult OnCreateShard(auth::IncomingPacket& packet);
		PacketParseResult OnEndShard(auth::IncomingPacket& packet);
		PacketParseResult OnResetInstance(auth::IncomingPacket& packet);
		PacketParseResult OnCharacterJoin(auth::IncomingPacket& packet);
		PacketParseResult OnCharacterLeave(auth::IncomingPacket& packet);
		PacketParseResult OnGroupChanged(auth::IncomingPacket& packet);
		PacketParseResult OnInventoryResult(auth::IncomingPacket& packet);

		void AnnounceMaps();
		void SendInstancePacket(uint8 opCode, const InstanceId& instanceId);
		void SendCharacterData(const Character& character);

		/// Saves a character, takes it off the node and tells the realm.
		void RemoveCharacter(uint64 guid, uint8 reason, bool isReported = true);
		void DestroyIfUnused(const InstanceId& instanceId);

		/// Builds the character the way a world node does, without putting it into a world.
		[[nodiscard]] std::shared_ptr<GamePlayerS> BuildCharacter(const CharacterData& data) const;

	private:
		asio::io_service& m_ioService;
		TimerQueue& m_timerQueue;
		const proto::Project& m_project;
		String m_name;
		SHA1Hash m_passwordHash;
		std::vector<uint32> m_maps;
		uint32 m_capacity;
		std::optional<auth::SrpClient> m_login;
		bool m_isLoggedIn { false };
		uint32 m_nextOperation { 1 };

		std::unordered_map<uint64, Character> m_characters;
		std::map<InstanceId, Instance> m_instances;

		/// When the saves were sent that the realm has not confirmed yet, by operation.
		std::unordered_map<uint32, GameTime> m_pendingSaves;
		std::map<uint8, uint64> m_ignoredOrders;
	};
}
