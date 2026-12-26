// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "load_statistics.h"

#include "messaging/message_bus.h"
#include "node_id.h"
#include "services/channels/channel_messages.h"
#include "services/gate/gate_messages.h"

#include "base/big_number.h"
#include "base/non_copyable.h"
#include "base/signal.h"
#include "game/game.h"

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace mmo
{
	struct CharacterPlaced;
	struct CharacterProfile;

	/// Plays one worker of the realm: has sessions without clients and asks the services what a real worker would ask for them, in the
	/// same order. What workers send each other or to world nodes is left out, because the hub has nothing to do with it.
	///
	/// Main thread only.
	class HubWorker final : public NonCopyable
	{
	public:
		/// The character is in the world.
		signal<void(uint32 client)> entered;

		/// The character is on the map it wanted to go to.
		signal<void(uint32 client)> mapChanged;

		/// The session has ended on its own. Contains the reason.
		signal<void(uint32 client, const String& reason)> failed;

		/// A character has left one instance and is in another one. Nil and 0 stand for none.
		signal<void(NodeId fromNode, const InstanceId& from, NodeId toNode, const InstanceId& to)> instanceChanged;

	public:
		/// @param bus Has to have its number as a worker.
		/// @param report Receives how long the answers take, and what goes wrong.
		/// @param firstCharacter The character of the first client. The others follow.
		/// @param index Makes the numbers of sessions different from those of the other played workers.
		explicit HubWorker(MessageBus& bus, LoadReport& report, uint64 firstCharacter, uint32 index);

	public:
		/// Logs a client in, which must not have a session.
		void Login(uint32 client, uint32 map);

		/// Ends the session of a client, however far it has come.
		void Logout(uint32 client);

		/// Goes to another map. Only in the world.
		void ChangeMap(uint32 client, uint32 map);

		/// Looks for the recipient of a whisper. The text would go from worker to worker.
		void Whisper(uint32 client, const String& name);

		/// Writes to the first channel of the character.
		/// @returns false if it has none.
		bool WriteToChannel(uint32 client);

		/// Tells the login server how full this worker is, if that has changed. To be called once a second.
		void ReportLoad();

		/// Tells a new hub what is here.
		void Report();

		/// Whether the character is in the world and not on its way.
		[[nodiscard]] bool IsInWorld(uint32 client) const;

		/// Gets the group of a client, 0 without one.
		[[nodiscard]] uint64 GetGroup(uint32 client) const;

		/// Gets the map of a client.
		[[nodiscard]] uint32 GetMap(uint32 client) const;

		/// Gets the number of requests that wait for their answer.
		[[nodiscard]] size_t GetOpenRequests() const { return m_openRequests; }

	private:
		enum class State : uint8
		{
			LoggingIn,
			InWorld,
			ChangingMap
		};

		struct Session
		{
			uint32 client = 0;
			State state = State::LoggingIn;
			uint64 character = 0;

			/// 0 until the step that needs it has begun.
			uint64 account = 0;
			uint64 connection = 0;
			uint64 claim = 0;
			uint64 realmSession = 0;
			uint64 placement = 0;

			bool isOpen = false;

			/// Friend list and group are open, and nobody knows the character yet.
			bool isLoading = false;
			bool isOnline = false;
			uint64 group = 0;
			uint32 map = 0;
			NodeId node = 0;
			InstanceId instance;
			std::vector<ChannelRoom> channels;
		};
		using SessionPtr = std::shared_ptr<Session>;

	private:
		/// Takes everything the services send to workers without being asked.
		void HandleMessages();

		/// Sends a request for a session. If there is no answer, the session ends.
		/// @param answered Not called if the session has ended meanwhile.
		template<class T, class F>
		void Ask(const SessionPtr& session, ServiceId service, T request, HubRequest kind, GameTime limit, F answered);

		template<class T>
		void Tell(ServiceId service, T message);

		void OpenSession(const SessionPtr& session, const SessionVerified& verified);
		void Claim(const SessionPtr& session);
		void LoadCharacter(const SessionPtr& session);
		void Place(const SessionPtr& session, uint32 map);
		void OnPlaced(const SessionPtr& session, uint32 map, const CharacterPlaced& placed);
		void SetInstance(Session& session, NodeId node, const InstanceId& instance);

		/// Gives back everything a session has, and forgets it.
		void End(const SessionPtr& session);
		void Fail(const SessionPtr& session, const String& reason);

		/// @returns nullptr if there is none.
		[[nodiscard]] const Session* Find(uint32 client) const;
		[[nodiscard]] SessionPtr FindCharacter(uint64 character) const;
		[[nodiscard]] CharacterProfile MakeProfile(const Session& session) const;

		[[nodiscard]] uint64 MakeId() { return ++m_lastId; }

	private:
		MessageBus& m_bus;
		LoadReport& m_report;
		uint64 m_firstCharacter;
		uint64 m_lastId;
		BigNumber m_sessionKey;
		std::unordered_map<uint32, SessionPtr> m_sessions;
		std::optional<WorkerLoad> m_reportedLoad;
		size_t m_openRequests = 0;
	};
}
