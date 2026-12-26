// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/signal.h"
#include "game/game.h"
#include "realm_link/realm_links.h"
#include "realm_link/save_keeper.h"

#include <map>
#include <memory>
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
	class LoadNode final : public NonCopyable
	{
	public:
		/// How long the login may take.
		static constexpr GameTime LoginLimit = constants::OneSecond * 15;

	public:
		/// The node is logged in, has announced its maps and has a link to a worker.
		signal<void()> ready;

		/// A link to the realm is lost or was never made. Contains the reason.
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

		/// Checks the links. To be called several times a second.
		void Update();

		/// Whether the character is on this node.
		[[nodiscard]] bool HasCharacter(uint64 guid) const { return m_characters.contains(guid); }

		/// Whether the character is on this node and in a group.
		[[nodiscard]] bool IsGrouped(uint64 guid) const;

		/// Saves a character with its items, as nodes do every minute.
		void Save(uint64 guid);

		/// Reports a character's health and position to its group.
		void SendGroupUpdate(uint64 guid);

		/// Asks for a place on another map. The character goes there with the answer.
		void RequestMapChange(uint64 guid, uint32 mapId);

		/// Gets the map a character is on.
		[[nodiscard]] uint32 GetMapOf(uint64 guid) const;

		/// Gets the number of saves the realm has not confirmed yet.
		[[nodiscard]] size_t GetPendingSaves() const { return m_pendingSaves.size(); }

		/// Gets the number of saves of all kinds that are not confirmed. Those a newer one has replaced do not count.
		[[nodiscard]] size_t GetUnwrittenSaves() const { return m_saves.GetCount(); }

		/// Forgets the saves that are not confirmed.
		void ForgetPendingSaves() { m_pendingSaves.clear(); }

		/// Gets how often the realm sent orders the tool does not carry out, by op code.
		[[nodiscard]] const std::map<uint8, uint64>& GetIgnoredOrders() const { return m_ignoredOrders; }

	private:
		struct Character
		{
			std::unique_ptr<CharacterData> data;
			GameTime joined = 0;
			WorkerId worker = 0;
			CharacterStay stay;

			/// The last map change the realm was asked for.
			uint32 mapQuestion = 0;
			uint32 wantedMap = 0;
		};

		struct Instance
		{
			uint32 mapId = 0;
			uint32 players = 0;

			/// The realm wants it gone as soon as nobody is inside.
			bool isEnding = false;
		};

		struct PendingSave
		{
			GameTime sent = 0;
			WorkerId worker = 0;
		};

	private:
		PacketParseResult OnHubPacket(auth::IncomingPacket& packet);
		PacketParseResult OnWorkerPacket(WorkerId worker, auth::IncomingPacket& packet);
		PacketParseResult OnCreateShard(auth::IncomingPacket& packet);
		PacketParseResult OnEndShard(auth::IncomingPacket& packet);
		PacketParseResult OnResetInstance(auth::IncomingPacket& packet);
		PacketParseResult OnCharacterJoin(WorkerId worker, auth::IncomingPacket& packet);
		PacketParseResult OnCharacterLeave(auth::IncomingPacket& packet);
		PacketParseResult OnGroupChanged(auth::IncomingPacket& packet);
		PacketParseResult OnTeleportAnswer(auth::IncomingPacket& packet);
		PacketParseResult OnSaveDone(auth::IncomingPacket& packet);

		void AnnounceMaps();

		/// Tells a new hub what this node has.
		void ReportToHub();
		void Fail(const String& reason);
		void SendInstancePacket(uint8 opCode, const InstanceId& instanceId);
		void SendCharacterData(const Character& character);

		/// Sends a save, and keeps it until the realm is done with it.
		/// @returns Its number.
		uint64 SendSave(uint64 guid, const Character& character, uint8 opCode, const std::function<void(io::Writer&)>& write);

		/// Saves a character, takes it off the node and tells the realm.
		void RemoveCharacter(uint64 guid, uint8 reason, bool isReported = true);

		/// A worker is lost, and with it its characters.
		void RemoveWorker(WorkerId worker, uint64 link);
		void DestroyIfUnused(const InstanceId& instanceId);

		/// Builds the character the way a world node does, without putting it into a world.
		[[nodiscard]] std::shared_ptr<GamePlayerS> BuildCharacter(const CharacterData& data) const;

	private:
		TimerQueue& m_timerQueue;
		const proto::Project& m_project;
		RealmLinks m_links;
		SaveKeeper m_saves;
		String m_name;
		SHA1Hash m_passwordHash;
		std::vector<uint32> m_maps;
		uint32 m_capacity;
		bool m_isReady { false };

		/// When to give the login up, 0 if there is none.
		GameTime m_loginDeadline { 0 };

		std::unordered_map<uint64, Character> m_characters;
		std::map<InstanceId, Instance> m_instances;

		/// When the saves were sent that the realm has not confirmed yet, by save. Only those of items, which are measured.
		std::unordered_map<uint64, PendingSave> m_pendingSaves;
		std::map<uint8, uint64> m_ignoredOrders;
	};
}
