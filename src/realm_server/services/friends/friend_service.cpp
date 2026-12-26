// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "friend_service.h"

#include "services/directory/directory_messages.h"

#include "game_protocol/game_protocol.h"
#include "log/default_log_levels.h"

#include <ranges>
#include <algorithm>
#include <cctype>
#include <map>

namespace mmo
{
	namespace
	{
		constexpr Endpoint Self = Endpoint::Service(ServiceId::Friends);

		/// The order the database sorts names in.
		bool ComesBefore(const FriendData& left, const FriendData& right)
		{
			return std::lexicographical_compare(left.name.begin(), left.name.end(), right.name.begin(), right.name.end(),
				[](const unsigned char a, const unsigned char b) { return std::tolower(a) < std::tolower(b); });
		}

		std::vector<uint64> GetIds(const std::vector<FriendData>& friends)
		{
			std::vector<uint64> ids;
			for (const FriendData& entry : friends)
			{
				ids.push_back(entry.guid);
			}
			return ids;
		}
	}

	FriendService::FriendService(MessageBus& bus, AsyncFriendDatabase& database)
		: m_bus(bus)
		, m_database(database)
	{
		bus.Answer<OpenFriendList>(Self, [this](const Endpoint sender, const OpenFriendList& request, std::function<void(FriendListOpened)> answer)
		{
			OnOpen(sender.GetWorker(), request, std::move(answer));
		});
		bus.Handle<CloseFriendList>(Self, [this](const Endpoint sender, const CloseFriendList& message) { OnClose(sender.GetWorker(), message); });
		bus.Handle<AddFriend>(Self, [this](Endpoint, const AddFriend& message) { OnAdd(message); });
		bus.Handle<RemoveFriend>(Self, [this](Endpoint, const RemoveFriend& message) { OnRemove(message); });
		bus.Handle<AskFriendList>(Self, [this](Endpoint, const AskFriendList& message) { OnAsk(message.character); });

		bus.Subscribe<CharacterOnline>(Self, [this](const CharacterOnline& event) { OnOnline(event); });
		bus.Subscribe<CharacterInWorld>(Self, [this](const CharacterInWorld& event) { OnInWorld(event); });
		bus.Subscribe<CharacterOffline>(Self, [this](const CharacterOffline& event) { OnOffline(event); });
		bus.Subscribe<WorkerGone>(Self, [this](const WorkerGone& event) { OnWorkerGone(event.worker); });
		bus.Subscribe<CharacterLevelChanged>(Self, [this](const CharacterLevelChanged& event) { OnLevelChanged(event); });
		bus.Subscribe<CharacterRenamed>(Self, [this](const CharacterRenamed& event) { OnRenamed(event); });
		bus.Subscribe<CharacterDeleted>(Self, [this](const CharacterDeleted& event) { OnDeleted(event.character); });
	}

	void FriendService::OnServicesOpen()
	{
		const auto open = std::views::keys(m_lists);
		const std::vector<uint64> characters(open.begin(), open.end());
		for (const uint64 character : characters)
		{
			OnAsk(character);
		}
	}

	void FriendService::OnOpen(const WorkerId worker, const OpenFriendList& request, std::function<void(FriendListOpened)> answer)
	{
		Open(request.character, worker, request.session);
		Load(request.character, std::move(answer));
	}

	void FriendService::OnClose(const WorkerId worker, const CloseFriendList& message)
	{
		const auto list = m_lists.find(message.character);
		if (list != m_lists.end() && list->second.worker == worker && list->second.session == message.session)
		{
			Close(message.character);
		}
	}

	void FriendService::OnWorkerGone(const WorkerId worker)
	{
		std::vector<uint64> closed;
		for (const auto& [character, list] : m_lists)
		{
			if (list.worker == worker)
			{
				closed.push_back(character);
			}
		}

		for (const uint64 character : closed)
		{
			Close(character);
		}
	}

	void FriendService::OnAdd(const AddFriend& message)
	{
		const auto list = m_lists.find(message.character);
		if (list == m_lists.end() || !list->second.isLoaded)
		{
			WLOG("Character " << message.character << " cannot add a friend: its friend list is not loaded");
			return;
		}

		m_database.asyncRequestKeyed(message.character,
			[this, character = message.character, number = list->second.number, name = message.name](const std::optional<FriendData>& found)
			{
				OnFoundForAdding(character, number, name, found);
			}, &IFriendDatabase::FindCharacterByName, message.name);
	}

	void FriendService::OnFoundForAdding(const uint64 character, const uint64 number, const String& name, const std::optional<FriendData>& found)
	{
		List* const list = FindList(character, number);
		if (!list)
		{
			return;
		}

		if (!found)
		{
			SendResult(character, *list, game::friend_command_result::PlayerNotFound, name);
			return;
		}

		if (found->guid == character)
		{
			SendResult(character, *list, game::friend_command_result::CannotAddSelf, name);
			return;
		}

		const auto isFound = [&found](const FriendData& entry) { return entry.guid == found->guid; };
		if (std::any_of(list->friends.begin(), list->friends.end(), isFound))
		{
			SendResult(character, *list, game::friend_command_result::AlreadyFriends, name);
			return;
		}

		if (list->friends.size() >= game::MAX_FRIENDS)
		{
			SendResult(character, *list, game::friend_command_result::FriendListFull, name);
			return;
		}

		Insert(character, *list, *found);
		PublishFriends(character, *list);

		m_database.asyncRequestKeyed(character, [this, character, number, name, added = found->guid](const bool success)
		{
			List* const list = FindList(character, number);
			if (!success)
			{
				ELOG("Could not store that character " << added << " is a friend of character " << character);
				if (list)
				{
					Erase(character, *list, added);
					PublishFriends(character, *list);
				}
				return;
			}

			if (list)
			{
				SendList(character, *list);
				SendResult(character, *list, game::friend_command_result::Success, name);
			}
		}, &IFriendDatabase::AddFriend, character, found->guid);
	}

	void FriendService::OnRemove(const RemoveFriend& message)
	{
		const uint64 character = message.character;
		const auto it = m_lists.find(character);
		if (it == m_lists.end() || !it->second.isLoaded)
		{
			WLOG("Character " << character << " cannot remove a friend: its friend list is not loaded");
			return;
		}

		List& list = it->second;
		const auto entry = std::find_if(list.friends.begin(), list.friends.end(), [&message](const FriendData& candidate) { return candidate.name == message.name; });
		if (entry == list.friends.end())
		{
			SendResult(character, list, game::friend_command_result::NotFriends, message.name);
			return;
		}

		const std::optional<FriendData> removed = Erase(character, list, entry->guid);
		PublishFriends(character, list);

		m_database.asyncRequestKeyed(character, [this, character, number = list.number, removed = *removed](const bool success)
		{
			List* const list = FindList(character, number);
			if (!success)
			{
				ELOG("Could not store that character " << removed.guid << " is no longer a friend of character " << character);
				if (list)
				{
					Insert(character, *list, removed);
					PublishFriends(character, *list);
				}
				return;
			}

			if (list)
			{
				SendList(character, *list);
				SendResult(character, *list, game::friend_command_result::Success, removed.name);
			}
		}, &IFriendDatabase::RemoveFriend, character, removed->guid);
	}

	void FriendService::OnAsk(const uint64 character)
	{
		const auto it = m_lists.find(character);
		if (it == m_lists.end())
		{
			return;
		}

		if (it->second.isLoaded)
		{
			SendList(character, it->second);
			return;
		}

		it->second.isAwaited = true;
		if (!it->second.isLoading)
		{
			Load(character, {});
		}
	}

	void FriendService::OnOnline(const CharacterOnline& event)
	{
		// Whoever has the character on the list does not care about the session, so isAnnounced stays.
		OnlineCharacter& online = m_online[event.character];
		online.worker = event.worker;
		online.session = event.session;
		online.level = event.profile.level;
		if (!event.isReturning)
		{
			return;
		}

		// Who has it as a friend may have been here first, with the level from the database.
		for (const uint64 admirer : GetAdmirers(event.character))
		{
			std::ranges::find(m_lists.at(admirer).friends, event.character, &FriendData::guid)->level = event.profile.level;
		}
	}

	void FriendService::OnInWorld(const CharacterInWorld& event)
	{
		if (const auto online = m_online.find(event.character); online != m_online.end() && !online->second.isAnnounced)
		{
			online->second.isAnnounced = true;
			if (!event.isReturning)
			{
				AnnounceStatus(event.character, true);
			}
		}

		// An older session that counts again has lost its list to the newer one.
		if (!m_lists.contains(event.character))
		{
			Open(event.character, event.worker, event.session);
		}

		// It is sent when everybody is known. Placement needs the friends before that.
		if (event.isReturning)
		{
			Load(event.character, {});
			return;
		}
		OnAsk(event.character);
	}

	void FriendService::OnOffline(const CharacterOffline& event)
	{
		if (const auto online = m_online.find(event.character);
			online != m_online.end() && online->second.worker == event.worker && online->second.session == event.session)
		{
			const bool wasAnnounced = online->second.isAnnounced;
			m_online.erase(online);
			if (wasAnnounced)
			{
				AnnounceStatus(event.character, false);
			}
		}

		if (const auto list = m_lists.find(event.character); list != m_lists.end() && list->second.worker == event.worker && list->second.session == event.session)
		{
			Close(event.character);
		}
	}

	void FriendService::OnLevelChanged(const CharacterLevelChanged& event)
	{
		if (const auto online = m_online.find(event.character); online != m_online.end())
		{
			online->second.level = event.level;
		}

		for (const uint64 admirer : GetAdmirers(event.character))
		{
			List& list = m_lists.at(admirer);
			std::find_if(list.friends.begin(), list.friends.end(), [&event](const FriendData& entry) { return entry.guid == event.character; })->level = event.level;
			SendList(admirer, list);
		}
	}

	void FriendService::OnRenamed(const CharacterRenamed& event)
	{
		for (const uint64 admirer : GetAdmirers(event.character))
		{
			List& list = m_lists.at(admirer);
			std::ranges::find(list.friends, event.character, &FriendData::guid)->name = event.name;
			std::ranges::stable_sort(list.friends, ComesBefore);
			SendList(admirer, list);
		}
	}

	void FriendService::OnDeleted(const uint64 character)
	{
		for (const uint64 admirer : GetAdmirers(character))
		{
			List& list = m_lists.at(admirer);
			Erase(admirer, list, character);
			PublishFriends(admirer, list);
			SendList(admirer, list);
		}

		m_database.asyncRequestKeyed(character, [character](const bool success)
		{
			if (!success)
			{
				ELOG("Could not remove the deleted character " << character << " from the friend lists");
			}
		}, &IFriendDatabase::RemoveFromFriendLists, character);
	}

	FriendService::List& FriendService::Open(const uint64 character, const WorkerId worker, const uint64 session)
	{
		Close(character);

		List& list = m_lists[character];
		list.worker = worker;
		list.session = session;
		list.number = m_nextNumber++;
		return list;
	}

	void FriendService::Close(const uint64 character)
	{
		const auto it = m_lists.find(character);
		if (it == m_lists.end())
		{
			return;
		}

		for (const uint64 id : GetIds(it->second.friends))
		{
			Erase(character, it->second, id);
		}

		m_lists.erase(it);
		m_bus.Publish(Self, FriendsKnown{ character, {} });
	}

	void FriendService::Load(const uint64 character, std::function<void(FriendListOpened)> completed)
	{
		List& list = m_lists.at(character);
		list.isLoading = true;

		const auto loaded = [this, character, number = list.number, completed = std::move(completed)](const std::optional<std::vector<FriendData>>& friends)
		{
			OnLoaded(character, number, friends);
			if (completed)
			{
				const List* const list = FindList(character, number);
				completed(FriendListOpened{ list ? GetIds(list->friends) : std::vector<uint64>{} });
			}
		};
		m_database.asyncRequestKeyedOrFail(character, loaded, [loaded]() { loaded(std::nullopt); }, &IFriendDatabase::LoadFriendList, character);
	}

	void FriendService::OnLoaded(const uint64 character, const uint64 number, const std::optional<std::vector<FriendData>>& friends)
	{
		// Offline by now, or back with another login that loads for itself.
		List* const list = FindList(character, number);
		if (!list)
		{
			return;
		}

		list->isLoading = false;
		if (!friends)
		{
			ELOG("Could not load the friend list of character " << character);
			return;
		}

		list->isLoaded = true;
		for (const FriendData& entry : *friends)
		{
			Insert(character, *list, entry);
		}
		PublishFriends(character, *list);

		if (std::exchange(list->isAwaited, false))
		{
			SendList(character, *list);
		}
	}

	FriendService::List* FriendService::FindList(const uint64 character, const uint64 number)
	{
		const auto it = m_lists.find(character);
		return it != m_lists.end() && it->second.number == number ? &it->second : nullptr;
	}

	void FriendService::Insert(const uint64 character, List& list, FriendData added)
	{
		// The database hears about a new level only now and then.
		if (const auto online = m_online.find(added.guid); online != m_online.end())
		{
			added.level = online->second.level;
		}

		m_admirers[added.guid].insert(character);
		const auto position = std::upper_bound(list.friends.begin(), list.friends.end(), added, ComesBefore);
		list.friends.insert(position, std::move(added));
	}

	std::optional<FriendData> FriendService::Erase(const uint64 character, List& list, const uint64 removed)
	{
		const auto entry = std::find_if(list.friends.begin(), list.friends.end(), [removed](const FriendData& candidate) { return candidate.guid == removed; });
		if (entry == list.friends.end())
		{
			return std::nullopt;
		}

		std::optional<FriendData> result = std::move(*entry);
		list.friends.erase(entry);

		const auto admirers = m_admirers.find(removed);
		admirers->second.erase(character);
		if (admirers->second.empty())
		{
			m_admirers.erase(admirers);
		}
		return result;
	}

	void FriendService::SendList(const uint64 character, const List& list)
	{
		FriendList message{ character, {} };
		for (const FriendData& entry : list.friends)
		{
			message.friends.push_back({ entry.guid, entry.name, entry.level, entry.raceId, entry.classId, static_cast<uint8>(m_online.contains(entry.guid) ? 1 : 0) });
		}
		m_bus.Send(Self, Endpoint::Worker(list.worker), std::move(message));
	}

	void FriendService::SendResult(const uint64 character, const List& list, const uint8 result, const String& name)
	{
		m_bus.Send(Self, Endpoint::Worker(list.worker), FriendResult{ character, result, name });
	}

	void FriendService::AnnounceStatus(const uint64 character, const bool isOnline)
	{
		std::map<WorkerId, std::vector<uint64>> recipients;
		for (const uint64 admirer : GetAdmirers(character))
		{
			recipients[m_lists.at(admirer).worker].push_back(admirer);
		}

		for (auto& [worker, characters] : recipients)
		{
			m_bus.Send(Self, Endpoint::Worker(worker), FriendStatus{ character, static_cast<uint8>(isOnline ? 1 : 0), std::move(characters) });
		}
	}

	void FriendService::PublishFriends(const uint64 character, const List& list)
	{
		m_bus.Publish(Self, FriendsKnown{ character, GetIds(list.friends) });
	}

	std::set<uint64> FriendService::GetAdmirers(const uint64 character) const
	{
		const auto it = m_admirers.find(character);
		return it != m_admirers.end() ? it->second : std::set<uint64>{};
	}
}
