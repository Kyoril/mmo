// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/big_number.h"
#include "base/signal.h"
#include "base/typedefs.h"

#include "asio/io_service.hpp"

#include <memory>

namespace mmo
{
	/// Plays a game client: logs in at the realm, enters the world with its character and talks. It keeps nothing of what it
	/// sees, so that thousands fit into one process.
	class LoadClient final
	{
	public:
		enum class State : uint8
		{
			Closed,
			Connecting,
			Authenticating,
			CharacterList,
			Entering,
			InWorld,
			/// On the way to another map.
			ChangingMap
		};

	public:
		/// The character is in the world, after the login or a map change.
		signal<void()> enteredWorld;

		/// Somebody whispered. Contains the number the whisper carries.
		signal<void(uint64)> whisperReceived;

		/// The connection has ended without Leave having been called. Contains the reason.
		signal<void(const String&)> closed;

		/// The account has a character now (see SetCreatesCharacter).
		signal<void()> characterCreated;

	public:
		/// @param index Number of the client, see load_identity.
		/// @param sessionKey The session key of its account.
		explicit LoadClient(asio::io_service& ioService, uint32 index, const BigNumber& sessionKey);
		~LoadClient();

	public:
		/// Creates the character if the account has none, and does not enter the world.
		void SetCreatesCharacter() { m_createsCharacter = true; }

		/// Connects to the realm and goes on until the character is in the world.
		void Connect(const String& host, uint16 port);

		/// Closes the connection.
		void Leave();

		void Whisper(const String& target, uint64 stamp);
		void SendGroupChat();
		void SendChannelChat();
		void InviteToGroup(const String& target);

		[[nodiscard]] State GetState() const { return m_state; }
		[[nodiscard]] uint32 GetIndex() const { return m_index; }

		/// Gets the character, 0 before the realm has sent the character list.
		[[nodiscard]] uint64 GetCharacterGuid() const { return m_characterGuid; }

		/// Whether the client is a member of a chat channel.
		[[nodiscard]] bool HasChannel() const { return m_channelId != 0; }

		/// Gets the number of packets received from the realm over all connections.
		[[nodiscard]] uint64 GetPacketsReceived() const { return m_packetsReceived; }

	private:
		class Link;

		void SendChat(uint8 type, const String& message, const String& target);
		void OnEnded(const String& reason);

	private:
		asio::io_service& m_ioService;
		uint32 m_index;
		BigNumber m_sessionKey;
		State m_state { State::Closed };
		bool m_createsCharacter { false };
		uint64 m_characterGuid { 0 };
		uint32 m_channelId { 0 };
		uint64 m_packetsReceived { 0 };
		std::shared_ptr<Link> m_link;
	};
}
