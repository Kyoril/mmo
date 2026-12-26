// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "friend_messages.h"

#include "database.h"

#include <set>
#include <unordered_map>

namespace mmo
{
	struct CharacterDeleted;
	struct CharacterInWorld;
	struct CharacterLevelChanged;
	struct CharacterOffline;
	struct CharacterOnline;
	struct CharacterRenamed;

	/// Owns the friend lists of the characters that are logging in or online. Friendship is one-sided: only who has
	/// somebody on the list hears about them.
	///
	/// Changes show at once and are written behind. The player hears about success when it is stored.
	class FriendService final : public NonCopyable
	{
	public:
		explicit FriendService(MessageBus& bus, AsyncFriendDatabase& database);

	public:
		/// Everybody who was online before this hub has been heard of. Each gets the list once, because friends may have come
		/// or gone meanwhile.
		void OnServicesOpen();

	private:
		struct List
		{
			WorkerId worker = 0;
			uint64 session = 0;

			/// Identifies this opening, because a session can open the list of the same character again.
			uint64 number = 0;
			bool isLoaded = false;
			bool isLoading = false;

			/// Whether to send the list as soon as it is loaded.
			bool isAwaited = false;

			/// By name.
			std::vector<FriendData> friends;
		};

		struct OnlineCharacter
		{
			WorkerId worker = 0;
			uint64 session = 0;
			uint8 level = 0;

			/// Whether those who have it on their list were told that it is online.
			bool isAnnounced = false;
		};

	private:
		void OnOpen(WorkerId worker, const OpenFriendList& request, std::function<void(FriendListOpened)> answer);
		void OnClose(WorkerId worker, const CloseFriendList& message);
		void OnWorkerGone(WorkerId worker);
		void OnAdd(const AddFriend& message);
		void OnFoundForAdding(uint64 character, uint64 number, const String& name, const std::optional<FriendData>& found);
		void OnRemove(const RemoveFriend& message);
		void OnAsk(uint64 character);

		void OnOnline(const CharacterOnline& event);
		void OnInWorld(const CharacterInWorld& event);
		void OnOffline(const CharacterOffline& event);
		void OnLevelChanged(const CharacterLevelChanged& event);
		void OnRenamed(const CharacterRenamed& event);
		void OnDeleted(uint64 character);

		List& Open(uint64 character, WorkerId worker, uint64 session);
		void Close(uint64 character);

		/// @param completed Called with the friends, or with nobody if the list could not be loaded or is not wanted
		///        any more. May be empty.
		void Load(uint64 character, std::function<void(FriendListOpened)> completed);
		void OnLoaded(uint64 character, uint64 number, const std::optional<std::vector<FriendData>>& friends);

		/// Gets the list if it is still the same opening.
		[[nodiscard]] List* FindList(uint64 character, uint64 number);
		void Insert(uint64 character, List& list, FriendData added);

		/// Takes somebody off a list.
		/// @returns Who it was, or nothing if they were not on the list.
		std::optional<FriendData> Erase(uint64 character, List& list, uint64 removed);

		void SendList(uint64 character, const List& list);
		void SendResult(uint64 character, const List& list, uint8 result, const String& name);
		void AnnounceStatus(uint64 character, bool isOnline);
		void PublishFriends(uint64 character, const List& list);

		/// Gets who has a character on an open list.
		[[nodiscard]] std::set<uint64> GetAdmirers(uint64 character) const;

	private:
		MessageBus& m_bus;
		AsyncFriendDatabase& m_database;
		std::unordered_map<uint64, List> m_lists;
		std::unordered_map<uint64, OnlineCharacter> m_online;

		/// Who has a character on an open list. No set is empty.
		std::unordered_map<uint64, std::set<uint64>> m_admirers;
		uint64 m_nextNumber = 1;
	};
}
