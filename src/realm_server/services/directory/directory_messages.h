// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "auth_protocol/auth_protocol.h"
#include "messaging/message_bus.h"
#include "messaging/message_lists.h"
#include "node_id.h"

namespace mmo
{
	/// What others see of a character, whether they are near it or not.
	struct CharacterProfile
	{
		String name;
		uint8 level = 0;
		uint32 raceId = 0;
		uint32 classId = 0;

		void Write(io::Writer& writer) const
		{
			writer << io::write_dynamic_range<uint8>(name) << io::write<uint8>(level) << io::write<uint32>(raceId) << io::write<uint32>(classId);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read_container<uint8>(name) >> io::read<uint8>(level) >> io::read<uint32>(raceId) >> io::read<uint32>(classId);
		}
	};

	/// Worker to directory: a session now plays this character.
	struct CharacterEntered
	{
		static constexpr MessageId Id = MessageId::CharacterEntered;

		uint64 character = 0;

		/// Identifies the session among all sessions its worker ever had.
		uint64 session = 0;
		CharacterProfile profile;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint64>(session);
			profile.Write(writer);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint64>(character) >> io::read<uint64>(session)) && profile.Read(reader);
		}
	};

	/// Worker to directory: the session no longer plays this character.
	struct CharacterLeft
	{
		static constexpr MessageId Id = MessageId::CharacterLeft;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Event of the directory: a character is online in this session. Comes again, without the character having
	/// been offline, when it has a newer session.
	struct CharacterOnline
	{
		static constexpr MessageId Id = MessageId::CharacterOnline;

		uint64 character = 0;
		WorkerId worker = 0;
		uint64 session = 0;
		CharacterProfile profile;

		/// Whether it was online before the hub was replaced, which is no news to anybody.
		bool isReturning = false;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint16>(worker) << io::write<uint64>(session) << io::write<uint8>(isReturning);
			profile.Write(writer);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint64>(character) >> io::read<uint16>(worker) >> io::read<uint64>(session) >> io::read<uint8>(isReturning)) && profile.Read(reader);
		}
	};

	/// Worker to directory: the character entered the world after logging in. Until then the login can still fail.
	struct CharacterReachedWorld
	{
		static constexpr MessageId Id = MessageId::CharacterReachedWorld;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Event of the directory: the session of a character that is online is in the world. Follows CharacterOnline.
	struct CharacterInWorld
	{
		static constexpr MessageId Id = MessageId::CharacterInWorld;

		uint64 character = 0;
		WorkerId worker = 0;
		uint64 session = 0;

		/// See CharacterOnline.
		bool isReturning = false;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint16>(worker) << io::write<uint64>(session) << io::write<uint8>(isReturning); }
		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read<uint64>(character) >> io::read<uint16>(worker) >> io::read<uint64>(session) >> io::read<uint8>(isReturning);
		}
	};

	/// Worker to directory: the character has another level now.
	struct CharacterLeveled
	{
		static constexpr MessageId Id = MessageId::CharacterLeveled;

		uint64 character = 0;
		uint64 session = 0;
		uint8 level = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint8>(level); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint8>(level); }
	};

	/// Event of the directory: a character that is online has another level now.
	struct CharacterLevelChanged
	{
		static constexpr MessageId Id = MessageId::CharacterLevelChanged;

		uint64 character = 0;
		uint8 level = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint8>(level); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint8>(level); }
	};

	/// Worker to directory: the character is being deleted.
	struct DeleteCharacter
	{
		static constexpr MessageId Id = MessageId::DeleteCharacter;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Event of the directory: a character is gone for good. Everybody forgets what refers to it.
	struct CharacterDeleted
	{
		static constexpr MessageId Id = MessageId::CharacterDeleted;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Worker to directory: a character has another name now. Nobody plays it.
	struct RenameCharacter
	{
		static constexpr MessageId Id = MessageId::RenameCharacter;

		uint64 character = 0;
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character) >> io::read_container<uint8>(name)); }
	};

	/// Event of the directory: a character has another name now. Everybody who shows the old one replaces it.
	struct CharacterRenamed
	{
		static constexpr MessageId Id = MessageId::CharacterRenamed;

		uint64 character = 0;
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character) >> io::read_container<uint8>(name)); }
	};

	/// Event of the directory: this session of a character is over. The character may still be online in another
	/// one, so a receiver has to compare the session with the one it knows.
	struct CharacterOffline
	{
		static constexpr MessageId Id = MessageId::CharacterOffline;

		uint64 character = 0;
		WorkerId worker = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint16>(worker) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint16>(worker) >> io::read<uint64>(session); }
	};

	/// Event of the directory: a worker is lost. CharacterOffline came for its characters that were online. Everybody forgets
	/// the sessions of others, which were still loading.
	struct WorkerGone
	{
		static constexpr MessageId Id = MessageId::WorkerGone;

		WorkerId worker = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint16>(worker); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint16>(worker)); }
	};

	/// Answer of the directory to FindCharacter.
	struct CharacterFound
	{
		static constexpr MessageId Id = MessageId::CharacterFound;

		/// If not set, the other fields mean nothing.
		bool isOnline = false;
		uint64 character = 0;
		WorkerId worker = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isOnline) << io::write<uint64>(character) << io::write<uint16>(worker); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint8>(isOnline) >> io::read<uint64>(character) >> io::read<uint16>(worker); }
	};

	/// Request to the directory: who is online under this name? Upper and lower case count.
	struct FindCharacter
	{
		static constexpr MessageId Id = MessageId::FindCharacter;
		using Answer = CharacterFound;

		String name;

		void Write(io::Writer& writer) const { writer << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read_container<uint8>(name); }
	};

	/// Answer to NameCharacters.
	struct CharactersNamed
	{
		static constexpr MessageId Id = MessageId::CharactersNamed;

		/// In the order of the request, empty for whoever is offline.
		std::vector<String> names;

		void Write(io::Writer& writer) const { WriteList(writer, names); }
		[[nodiscard]] bool Read(io::Reader& reader) { return ReadList(reader, names); }
	};

	/// Request to the directory: what are the names of these characters?
	struct NameCharacters
	{
		static constexpr MessageId Id = MessageId::NameCharacters;
		using Answer = CharactersNamed;

		std::vector<uint64> characters;

		void Write(io::Writer& writer) const { WriteList(writer, characters); }
		[[nodiscard]] bool Read(io::Reader& reader) { return ReadList(reader, characters); }
	};

	/// Directory to worker: a character got mail.
	struct MailArrived
	{
		static constexpr MessageId Id = MessageId::MailArrived;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Worker to directory: a character got mail. If it is online, its worker hears of it.
	struct NotifyMail
	{
		static constexpr MessageId Id = MessageId::NotifyMail;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Answer of the directory to OpenSession.
	struct SessionOpened
	{
		static constexpr MessageId Id = MessageId::SessionOpened;

		/// If not set, a newer session of the account came meanwhile, and this one has to go.
		bool isOpen = false;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isOpen); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint8>(isOpen)); }
	};

	/// Request to the directory: a verified client wants to use its account. Older sessions of the account are kicked, and
	/// the answer comes when they are gone. CloseSession has to follow in any case.
	struct OpenSession
	{
		static constexpr MessageId Id = MessageId::OpenSession;
		using Answer = SessionOpened;

		uint64 account = 0;

		/// Identifies the connection among all its worker ever had.
		uint64 connection = 0;

		/// See SessionVerified. 0 if there was none.
		uint64 verification = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(account) << io::write<uint64>(connection) << io::write<uint64>(verification); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(account) >> io::read<uint64>(connection) >> io::read<uint64>(verification); }
	};

	/// Worker to directory: a connection that asked for an account is gone.
	struct CloseSession
	{
		static constexpr MessageId Id = MessageId::CloseSession;

		uint64 account = 0;
		uint64 connection = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(account) << io::write<uint64>(connection); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(account) >> io::read<uint64>(connection); }
	};

	/// Answer to CloseAccount: the account has no session.
	struct AccountClosed
	{
		static constexpr MessageId Id = MessageId::AccountClosed;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};

	/// To the directory: an account was deleted. Its sessions are kicked and it gets no new ones. Answered as soon as they
	/// are gone and their data is written.
	struct CloseAccount
	{
		static constexpr MessageId Id = MessageId::CloseAccount;
		using Answer = AccountClosed;

		uint64 account = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(account); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(account)); }
	};

	/// Order to the directory: all sessions of an account have to go.
	struct KickAccount
	{
		static constexpr MessageId Id = MessageId::KickAccount;

		uint64 account = 0;

		/// Whether the client is told the reason.
		bool hasReason = false;
		uint8 reason = 0;

		/// Also meant are sessions with this verification or an older one that are not opened yet. 0 for none.
		uint64 verifiedUpTo = 0;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(account) << io::write<uint8>(hasReason) << io::write<uint8>(reason) << io::write<uint64>(verifiedUpTo);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint64>(account) >> io::read<uint8>(hasReason) >> io::read<uint8>(reason) >> io::read<uint64>(verifiedUpTo)) &&
				(!hasReason || reason < auth::session_kick_reason::Count_);
		}
	};

	/// Directory to worker: this connection has to go. Ignored if it is gone.
	struct KickSession
	{
		static constexpr MessageId Id = MessageId::KickSession;

		uint64 connection = 0;

		/// Whether the client is told the reason.
		bool hasReason = false;
		uint8 reason = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(connection) << io::write<uint8>(hasReason) << io::write<uint8>(reason); }
		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint64>(connection) >> io::read<uint8>(hasReason) >> io::read<uint8>(reason)) && (!hasReason || reason < auth::session_kick_reason::Count_);
		}
	};

	/// Answer of the directory to ClaimCharacter.
	struct CharacterClaimed
	{
		static constexpr MessageId Id = MessageId::CharacterClaimed;

		/// If not set, the claim was released while it waited, or the database could not store its number.
		bool isGranted = false;

		/// The session number of the character. The database refuses writes with an older one.
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isGranted) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint8>(isGranted) >> io::read<uint64>(session)); }
	};

	/// Request to the directory for a character, to play it or to change it while it is offline. The answer comes when nobody
	/// else has the character. ReleaseCharacter has to follow in any case, also without an answer.
	struct ClaimCharacter
	{
		static constexpr MessageId Id = MessageId::ClaimCharacter;
		using Answer = CharacterClaimed;

		uint64 character = 0;

		/// Number of the claim. Its worker never uses it again.
		uint64 claim = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(claim); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(claim); }
	};

	/// Worker to directory: a claim is over. What the worker got of the character is saved.
	struct ReleaseCharacter
	{
		static constexpr MessageId Id = MessageId::ReleaseCharacter;

		uint64 character = 0;
		uint64 claim = 0;

		/// The world node that had the character when the worker lost its link to it, and that link. The node may keep saves the
		/// worker did not get. 0 if the worker got everything.
		NodeId keeper = 0;
		uint64 link = 0;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint64>(claim) << io::write<uint64>(keeper) << io::write<uint64>(link);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read<uint64>(character) >> io::read<uint64>(claim) >> io::read<uint64>(keeper) >> io::read<uint64>(link);
		}
	};

	/// The answer to DeliverWhisper.
	struct WhisperDelivered
	{
		static constexpr MessageId Id = MessageId::WhisperDelivered;

		/// Whether the player was still there.
		uint8 isShown = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isShown); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint8>(isShown)); }
	};

	/// Worker to worker: show this whisper to one of your players.
	struct DeliverWhisper
	{
		static constexpr MessageId Id = MessageId::DeliverWhisper;
		using Answer = WhisperDelivered;

		uint64 recipient = 0;
		uint64 sender = 0;
		String text;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(recipient) << io::write<uint64>(sender) << io::write_dynamic_range<uint16>(text);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read<uint64>(recipient) >> io::read<uint64>(sender) >> io::read_container<uint16>(text);
		}
	};

	/// Worker to directory, when a hub has taken it over: the open sessions. Like the others of this kind it can come in parts,
	/// and WorkerReported follows.
	struct SessionsReturned
	{
		static constexpr MessageId Id = MessageId::SessionsReturned;

		std::vector<OpenSession> sessions;

		void Write(io::Writer& writer) const { WriteList(writer, sessions); }
		[[nodiscard]] bool Read(io::Reader& reader) { return ReadList(reader, sessions); }
	};

	/// Worker to directory, when a hub has taken it over: the characters that are played.
	struct CharactersReturned
	{
		static constexpr MessageId Id = MessageId::CharactersReturned;

		struct Entry
		{
			uint64 character = 0;
			uint64 session = 0;
			CharacterProfile profile;
			bool isInWorld = false;

			void Write(io::Writer& writer) const
			{
				writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint8>(isInWorld);
				profile.Write(writer);
			}

			[[nodiscard]] bool Read(io::Reader& reader)
			{
				return (reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint8>(isInWorld)) && profile.Read(reader);
			}
		};

		/// Of two sessions of one character the later one counts.
		std::vector<Entry> characters;

		void Write(io::Writer& writer) const { WriteList(writer, characters); }
		[[nodiscard]] bool Read(io::Reader& reader) { return ReadList(reader, characters); }
	};

	/// Worker to directory, when a hub has taken it over: the characters it has, also those whose data is still being written.
	struct ClaimsReturned
	{
		static constexpr MessageId Id = MessageId::ClaimsReturned;

		struct Entry
		{
			uint64 character = 0;
			uint64 claim = 0;

			/// See CharacterClaimed.
			uint64 session = 0;

			void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(claim) << io::write<uint64>(session); }
			[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character) >> io::read<uint64>(claim) >> io::read<uint64>(session)); }
		};

		std::vector<Entry> claims;

		void Write(io::Writer& writer) const { WriteList(writer, claims); }
		[[nodiscard]] bool Read(io::Reader& reader) { return ReadList(reader, claims); }
	};

	/// Worker to the gate, after everything else a hub that has taken it over has to know.
	struct WorkerReported
	{
		static constexpr MessageId Id = MessageId::WorkerReported;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};

	/// Directory to worker: whoever plays this character has to go, another worker has it. Ignored if nobody does.
	struct KickCharacter
	{
		static constexpr MessageId Id = MessageId::KickCharacter;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};
}
