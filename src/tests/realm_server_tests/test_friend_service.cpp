// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "message_bus_fixture.h"

#include "realm_server/services/directory/directory_messages.h"
#include "realm_server/services/friends/friend_service.h"

#include "game_protocol/game_protocol.h"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	constexpr WorkerId OtherWorker = 2;
	constexpr uint64 Anna = 10;
	constexpr uint64 Berta = 20;
	constexpr uint64 Carla = 30;

	using Lines = std::vector<std::string>;

	/// Keeps friend lists like the tables do.
	struct MemoryFriendDatabase final : IFriendDatabase
	{
		std::map<uint64, FriendData> characters{
			{ Anna, { Anna, "Anna", 1, 3, 4 } },
			{ Berta, { Berta, "Berta", 2, 3, 4 } },
			{ Carla, { Carla, "Carla", 5, 3, 4 } } };
		std::map<uint64, std::vector<uint64>> lists;
		bool loadFails = false;
		bool loadThrows = false;
		bool writeFails = false;

		void Write() const
		{
			if (writeFails)
			{
				throw std::runtime_error("write failed");
			}
		}

		void AddFriend(const uint64 characterId, const uint64 friendId) override
		{
			Write();
			lists[characterId].push_back(friendId);
		}

		void RemoveFriend(const uint64 characterId, const uint64 friendId) override
		{
			Write();
			std::erase(lists[characterId], friendId);
		}

		std::optional<std::vector<FriendData>> LoadFriendList(const uint64 characterId) override
		{
			if (loadThrows)
			{
				throw std::runtime_error("load failed");
			}

			if (loadFails)
			{
				return std::nullopt;
			}

			std::vector<FriendData> result;
			for (const uint64 id : lists[characterId])
			{
				result.push_back(characters.at(id));
			}
			return result;
		}

		std::optional<FriendData> FindCharacterByName(const String name) override
		{
			for (const auto& [id, character] : characters)
			{
				if (character.name == name)
				{
					return character;
				}
			}
			return std::nullopt;
		}

		void RemoveFromFriendLists(const uint64 characterId) override
		{
			Write();
			for (auto& [owner, friends] : lists)
			{
				std::erase(friends, characterId);
			}
		}
	};

	struct FriendFixture : MessageBusFixture
	{
		MemoryFriendDatabase database;

		/// Answers of the database that have not arrived yet, if they are held back.
		std::vector<std::function<void()>> held;
		bool holdsAnswers = false;

		AsyncFriendDatabase asyncDatabase{
			[this](uint64, std::function<void(IFriendDatabase&)> work) { work(database); },
			[this](std::function<void()> result) { holdsAnswers ? held.push_back(std::move(result)) : queue.push_back(std::move(result)); } };

		FriendService friends{ bus, asyncDatabase };

		/// What the workers were told, in readable form, each starting with the worker.
		Lines log;

		/// Who is known to be a friend, as published.
		std::map<uint64, std::vector<uint64>> known;

		FriendFixture()
		{
			for (const WorkerId worker : { LocalWorker, OtherWorker })
			{
				const std::string prefix = std::to_string(worker) + ": ";
				bus.Handle<FriendList>(Endpoint::Worker(worker), [this, prefix](Endpoint, const FriendList& message)
				{
					std::string line = prefix + std::to_string(message.character) + " list";
					for (const FriendEntry& entry : message.friends)
					{
						line += " " + entry.name + "#" + std::to_string(entry.character) + "(" + std::to_string(entry.level) + "," + std::to_string(entry.raceId)
							+ "," + std::to_string(entry.classId) + ")" + (entry.isOnline ? "+" : "-");
					}
					log.push_back(line);
				});
				bus.Handle<FriendResult>(Endpoint::Worker(worker), [this, prefix](Endpoint, const FriendResult& message)
				{
					const char* const results[] = { "ok", "already", "full", "target full", "not found", "self", "pending", "no friend" };
					log.push_back(prefix + std::to_string(message.character) + " " + results[message.result] + " " + message.name);
				});
				bus.Handle<FriendStatus>(Endpoint::Worker(worker), [this, prefix](Endpoint, const FriendStatus& message)
				{
					std::string line = prefix + std::to_string(message.character) + (message.isOnline ? " online for" : " offline for");
					for (const uint64 recipient : message.recipients)
					{
						line += " " + std::to_string(recipient);
					}
					log.push_back(line);
				});
			}
			bus.Subscribe<FriendsKnown>(Endpoint::Service(ServiceId::Placement), [this](const FriendsKnown& event) { known[event.character] = event.friends; });
		}

		template<class T>
		void Send(T message, const WorkerId worker = LocalWorker)
		{
			bus.Send(Endpoint::Worker(worker), Endpoint::Service(ServiceId::Friends), std::move(message));
			Deliver();
		}

		template<class T>
		void Publish(T event)
		{
			bus.Publish(Endpoint::Service(ServiceId::Directory), std::move(event));
			Deliver();
		}

		/// Gets the friends in the answer, or nothing while there is none.
		std::shared_ptr<std::optional<std::vector<uint64>>> Open(const uint64 character, const uint64 session = 1, const WorkerId worker = LocalWorker)
		{
			auto result = std::make_shared<std::optional<std::vector<uint64>>>();
			bus.Request(Endpoint::Worker(worker), Endpoint::Service(ServiceId::Friends), OpenFriendList{ character, session },
				[result](const std::optional<FriendListOpened>& answer)
				{
					REQUIRE(answer);
					*result = answer->friends;
				});
			Deliver();
			return result;
		}

		void GoOnline(const uint64 character, const uint64 session = 1, const WorkerId worker = LocalWorker, const uint8 level = 9)
		{
			Publish(CharacterOnline{ character, worker, session, { database.characters.at(character).name, level, 3, 4 } });
		}

		void ReachWorld(const uint64 character, const uint64 session = 1, const WorkerId worker = LocalWorker) { Publish(CharacterInWorld{ character, worker, session }); }
		void GoOffline(const uint64 character, const uint64 session = 1, const WorkerId worker = LocalWorker) { Publish(CharacterOffline{ character, worker, session }); }

		void LogIn(const uint64 character, const uint64 session = 1, const WorkerId worker = LocalWorker, const uint8 level = 9)
		{
			Open(character, session, worker);
			GoOnline(character, session, worker, level);
			ReachWorld(character, session, worker);
		}

		void ReleaseAnswers()
		{
			for (auto& answer : std::exchange(held, {}))
			{
				queue.push_back(std::move(answer));
			}
			Deliver();
		}

		Lines TakeLog() { return std::exchange(log, {}); }
	};
}

TEST_CASE("Opening a friend list answers with the friends and tells placement", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Carla, Berta };

	const auto opened = f.Open(Anna);
	CHECK(*opened == std::vector<uint64>{ Berta, Carla });
	CHECK(f.known[Anna] == std::vector<uint64>{ Berta, Carla });
	CHECK(f.log.empty());
}

TEST_CASE("A friend list that could not be loaded is loaded when it is asked for", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta };
	f.database.loadFails = GENERATE(true, false);
	f.database.loadThrows = !f.database.loadFails;

	const auto opened = f.Open(Anna);
	REQUIRE(*opened);
	CHECK((*opened)->empty());
	CHECK(f.known[Anna].empty());

	// Nothing can be decided without the list.
	f.Send(AddFriend{ Anna, "Carla" });
	f.Send(RemoveFriend{ Anna, "Berta" });
	CHECK(f.log.empty());
	CHECK(f.database.lists[Anna] == std::vector<uint64>{ Berta });

	f.database.loadFails = false;
	f.database.loadThrows = false;
	f.Send(AskFriendList{ Anna });
	CHECK(f.log == Lines{ "1: 10 list Berta#20(2,3,4)-" });
	CHECK(f.known[Anna] == std::vector<uint64>{ Berta });
}

TEST_CASE("A friend list has the level and state of friends who are online", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta, Carla };
	f.LogIn(Berta, 5, OtherWorker, 7);
	f.TakeLog();
	f.LogIn(Anna);
	CHECK(f.TakeLog() == Lines{ "1: 10 list Berta#20(7,3,4)+ Carla#30(5,3,4)-" });

	f.Publish(CharacterLevelChanged{ Berta, 8 });
	CHECK(f.TakeLog() == Lines{ "1: 10 list Berta#20(8,3,4)+ Carla#30(5,3,4)-" });

	// The level stays when the friend is gone.
	f.GoOffline(Berta, 5, OtherWorker);
	f.TakeLog();
	f.Send(AskFriendList{ Anna });
	CHECK(f.TakeLog() == Lines{ "1: 10 list Berta#20(8,3,4)- Carla#30(5,3,4)-" });
}

TEST_CASE("A list opened after a friend leveled has the new level", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta };
	f.LogIn(Berta);
	f.Publish(CharacterLevelChanged{ Berta, 12 });
	f.TakeLog();
	f.LogIn(Anna);
	CHECK(f.TakeLog() == Lines{ "1: 10 list Berta#20(12,3,4)+" });
}

TEST_CASE("Only who has a character as a friend hears about it, one message per worker", "[friends]")
{
	FriendFixture f;
	f.database.characters[40] = { 40, "Dora", 1, 3, 4 };
	f.database.lists[Anna] = { Carla };
	f.database.lists[Berta] = { Carla };
	f.database.lists[40] = { Carla };
	f.database.lists[Carla] = { Anna };
	f.LogIn(Anna);
	f.LogIn(40);
	f.LogIn(Berta, 1, OtherWorker);
	f.TakeLog();

	f.LogIn(Carla);
	CHECK(f.TakeLog() == Lines{ "1: 30 online for 10 40", "2: 30 online for 20", "1: 30 list Anna#10(9,3,4)+" });

	f.GoOffline(Carla);
	CHECK(f.TakeLog() == Lines{ "1: 30 offline for 10 40", "2: 30 offline for 20" });
}

TEST_CASE("A character that never reached the world is not announced", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta };
	f.LogIn(Anna);
	f.TakeLog();

	f.Open(Berta);
	f.GoOnline(Berta);
	f.GoOffline(Berta);
	CHECK(f.log.empty());
}

TEST_CASE("The older session ending changes nothing", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta };
	f.database.lists[Berta] = { Anna };
	f.LogIn(Anna);
	f.LogIn(Berta, 1);
	f.TakeLog();

	SECTION("On another worker")
	{
		f.LogIn(Berta, 1, OtherWorker);
		CHECK(f.TakeLog() == Lines{ "2: 20 list Anna#10(9,3,4)+" });
		f.GoOffline(Berta, 1);
		f.Send(CloseFriendList{ Berta, 1 });
	}

	SECTION("On the same worker")
	{
		f.LogIn(Berta, 2);
		CHECK(f.TakeLog() == Lines{ "1: 20 list Anna#10(9,3,4)+" });
		f.GoOffline(Berta, 1);
		f.Send(CloseFriendList{ Berta, 1 });
	}

	CHECK(f.log.empty());
	CHECK(f.known[Berta] == std::vector<uint64>{ Anna });
	f.Send(AskFriendList{ Berta });
	CHECK(f.log.size() == 1);
}

TEST_CASE("An older session that counts again gets its list back", "[friends]")
{
	FriendFixture f;
	f.database.lists[Berta] = { Anna };
	f.LogIn(Berta, 1);
	f.Open(Berta, 2);
	f.GoOnline(Berta, 2);
	f.TakeLog();

	f.GoOffline(Berta, 2);
	f.GoOnline(Berta, 1);
	f.ReachWorld(Berta, 1);
	CHECK(f.TakeLog() == Lines{ "1: 20 list Anna#10(1,3,4)-" });
}

TEST_CASE("A closed list is forgotten", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta };
	f.Open(Anna, 3);
	f.Send(CloseFriendList{ Anna, 3 });
	CHECK(f.known[Anna].empty());

	f.Send(AskFriendList{ Anna });
	f.LogIn(Berta);
	CHECK(f.log == Lines{ "1: 20 list" });
}

TEST_CASE("The lists of a lost worker are closed", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Carla };
	f.database.lists[Berta] = { Carla };
	f.LogIn(Berta);

	// Still loading, so that nothing else tells that it is over.
	f.Open(Anna, 1, OtherWorker);
	f.TakeLog();
	f.Publish(WorkerGone{ OtherWorker });
	f.LogIn(Carla);
	CHECK(f.TakeLog() == Lines{ "1: 30 online for 20", "1: 30 list" });
}

TEST_CASE("A list that arrives after closing is dropped", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta };
	f.holdsAnswers = true;
	const auto opened = f.Open(Anna, 3);
	CHECK_FALSE(*opened);
	f.Send(CloseFriendList{ Anna, 3 });

	SECTION("Nobody waits for it")
	{
		f.ReleaseAnswers();
		REQUIRE(*opened);
		CHECK((*opened)->empty());
		CHECK(f.known[Anna].empty());
	}

	SECTION("The next login loads its own")
	{
		f.database.lists[Anna] = { Carla };
		const auto next = f.Open(Anna, 3);
		f.ReleaseAnswers();
		CHECK(*next == std::vector<uint64>{ Carla });
		CHECK(f.known[Anna] == std::vector<uint64>{ Carla });
	}
}

TEST_CASE("A list that is still loading is sent when it is there", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta };
	f.holdsAnswers = true;
	f.LogIn(Anna);
	f.Send(AskFriendList{ Anna });
	CHECK(f.held.size() == 1);
	CHECK(f.log.empty());

	f.ReleaseAnswers();
	CHECK(f.log == Lines{ "1: 10 list Berta#20(2,3,4)-" });
}

TEST_CASE("Adding a friend", "[friends]")
{
	FriendFixture f;
	f.LogIn(Anna);
	f.LogIn(Berta);
	f.TakeLog();

	SECTION("Stores it and sends the new list")
	{
		f.Send(AddFriend{ Anna, "Carla" });
		f.Send(AddFriend{ Anna, "Berta" });
		CHECK(f.log == Lines{ "1: 10 list Carla#30(5,3,4)-", "1: 10 ok Carla", "1: 10 list Berta#20(9,3,4)+ Carla#30(5,3,4)-", "1: 10 ok Berta" });
		CHECK(f.database.lists[Anna] == std::vector<uint64>{ Carla, Berta });
		CHECK(f.known[Anna] == std::vector<uint64>{ Berta, Carla });
	}

	SECTION("Says why it is not possible")
	{
		f.database.lists[Anna] = { Berta };
		f.LogIn(Anna, 2);
		f.TakeLog();
		f.Send(AddFriend{ Anna, "Nobody" });
		f.Send(AddFriend{ Anna, "Anna" });
		f.Send(AddFriend{ Anna, "Berta" });
		CHECK(f.log == Lines{ "1: 10 not found Nobody", "1: 10 self Anna", "1: 10 already Berta" });
	}

	SECTION("Two at once of the same name count once")
	{
		f.holdsAnswers = true;
		f.Send(AddFriend{ Anna, "Carla" });
		f.Send(AddFriend{ Anna, "Carla" });
		f.ReleaseAnswers();
		f.ReleaseAnswers();
		CHECK(f.log == Lines{ "1: 10 already Carla", "1: 10 list Carla#30(5,3,4)-", "1: 10 ok Carla" });
		CHECK(f.database.lists[Anna] == std::vector<uint64>{ Carla });
	}

	SECTION("Is undone if it cannot be stored")
	{
		f.database.writeFails = true;
		f.Send(AddFriend{ Anna, "Carla" });
		CHECK(f.log.empty());
		CHECK(f.known[Anna].empty());
		f.Send(AskFriendList{ Anna });
		CHECK(f.log == Lines{ "1: 10 list" });
	}

	SECTION("Is dropped if the character is gone meanwhile")
	{
		f.holdsAnswers = true;
		f.Send(AddFriend{ Anna, "Carla" });
		f.GoOffline(Anna);
		f.ReleaseAnswers();
		CHECK(f.log.empty());
		CHECK(f.database.lists[Anna].empty());
	}
}

TEST_CASE("A friend list has a limit, also for two friends at once", "[friends]")
{
	FriendFixture f;
	for (uint64 id = 100; id < 100 + game::MAX_FRIENDS - 1; ++id)
	{
		f.database.characters[id] = { id, "Friend" + std::to_string(id), 1, 3, 4 };
		f.database.lists[Anna].push_back(id);
	}
	f.LogIn(Anna);
	f.TakeLog();

	f.holdsAnswers = true;
	f.Send(AddFriend{ Anna, "Berta" });
	f.Send(AddFriend{ Anna, "Carla" });
	f.ReleaseAnswers();
	f.ReleaseAnswers();
	REQUIRE(f.log.size() == 3);
	CHECK(f.log[0] == "1: 10 full Carla");
	CHECK(f.log[2] == "1: 10 ok Berta");
	CHECK(f.database.lists[Anna].size() == game::MAX_FRIENDS);
}

TEST_CASE("Removing a friend", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta, Carla };
	f.LogIn(Anna);
	f.TakeLog();

	SECTION("Stores it and sends the new list")
	{
		f.Send(RemoveFriend{ Anna, "Berta" });
		CHECK(f.TakeLog() == Lines{ "1: 10 list Carla#30(5,3,4)-", "1: 10 ok Berta" });
		CHECK(f.database.lists[Anna] == std::vector<uint64>{ Carla });
		CHECK(f.known[Anna] == std::vector<uint64>{ Carla });

		f.Send(RemoveFriend{ Anna, "Berta" });
		CHECK(f.TakeLog() == Lines{ "1: 10 no friend Berta" });

		// Nobody hears about somebody who is no friend any more.
		f.LogIn(Berta);
		CHECK(f.TakeLog() == Lines{ "1: 20 list" });
	}

	SECTION("Is undone if it cannot be stored")
	{
		f.database.writeFails = true;
		f.Send(RemoveFriend{ Anna, "Berta" });
		CHECK(f.log.empty());
		CHECK(f.known[Anna] == std::vector<uint64>{ Berta, Carla });
	}
}

TEST_CASE("A deleted character disappears from all friend lists", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta, Carla };
	f.database.lists[Carla] = { Berta };
	f.LogIn(Anna);
	f.TakeLog();

	f.Publish(CharacterDeleted{ Berta });
	CHECK(f.TakeLog() == Lines{ "1: 10 list Carla#30(5,3,4)-" });
	CHECK(f.known[Anna] == std::vector<uint64>{ Carla });
	CHECK(f.database.lists[Anna] == std::vector<uint64>{ Carla });
	CHECK(f.database.lists[Carla].empty());

	f.database.writeFails = true;
	f.Publish(CharacterDeleted{ Carla });
	CHECK(f.TakeLog() == Lines{ "1: 10 list" });
}

TEST_CASE("A renamed friend is listed under the new name", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta, Carla };
	f.LogIn(Anna);
	f.log.clear();

	f.Publish(CharacterRenamed{ Berta, "Zora" });
	CHECK(f.log == Lines{ "1: 10 list Carla#30(5,3,4)- Zora#20(2,3,4)-" });

	f.log.clear();
	f.Send(RemoveFriend{ Anna, "Zora" });
	CHECK(f.database.lists[Anna] == std::vector<uint64>{ Carla });
}

TEST_CASE("When the services of a new hub open, each list is sent once and nobody is announced", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta };
	f.database.lists[Berta] = { Anna };
	f.holdsAnswers = GENERATE(false, true);
	f.Publish(CharacterOnline{ Anna, LocalWorker, 1, { "Anna", 9, 3, 4 }, true });
	f.Publish(CharacterInWorld{ Anna, LocalWorker, 1, true });
	f.Publish(CharacterOnline{ Berta, OtherWorker, 5, { "Berta", 7, 3, 4 }, true });
	f.Publish(CharacterInWorld{ Berta, OtherWorker, 5, true });
	CHECK(f.log.empty());

	// Whoever gives them a place asks for their friends before that.
	CHECK(f.known.contains(Anna) != f.holdsAnswers);

	f.friends.OnServicesOpen();
	f.Deliver();
	f.ReleaseAnswers();
	Lines lists = f.TakeLog();
	std::ranges::sort(lists);
	CHECK(lists == Lines{ "1: 10 list Berta#20(7,3,4)+", "2: 20 list Anna#10(9,3,4)+" });
	CHECK(f.known[Anna] == std::vector<uint64>{ Berta });

	f.GoOffline(Berta, 5, OtherWorker);
	CHECK(f.TakeLog() == Lines{ "1: 20 offline for 10" });
}

TEST_CASE("A returned character that was still on its way is announced when it arrives", "[friends]")
{
	FriendFixture f;
	f.database.lists[Anna] = { Berta };
	f.LogIn(Anna);
	f.Publish(CharacterOnline{ Berta, OtherWorker, 5, { "Berta", 7, 3, 4 }, true });
	f.friends.OnServicesOpen();
	f.Deliver();
	f.TakeLog();

	f.ReachWorld(Berta, 5, OtherWorker);
	CHECK(f.TakeLog() == Lines{ "1: 20 online for 10", "2: 20 list" });
}
