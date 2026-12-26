// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "message_bus_fixture.h"
#include "session_numbers.h"

#include "realm_server/services/directory/directory_service.h"
#include "realm_server/sessions/session_presence.h"
#include "realm_server/sessions/whisper.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	constexpr WorkerId OtherWorker = 2;

	struct DirectoryFixture : MessageBusFixture
	{
		SessionNumbers numbers;
		DirectoryService directory{ bus, numbers.GetRaise() };

		/// What the directory published, in readable form.
		std::vector<std::string> events;

		DirectoryFixture()
		{
			const Endpoint listener = Endpoint::Service(ServiceId::Channels);
			bus.Subscribe<CharacterOnline>(listener, [this](const CharacterOnline& event)
			{
				events.push_back((event.isReturning ? "back online " : "online ") + event.profile.name + (event.profile.level != 1 ? "(" + std::to_string(event.profile.level) + ")" : "") + " " + std::to_string(event.character) + " " + std::to_string(event.worker) + "/" + std::to_string(event.session));
			});
			bus.Subscribe<CharacterInWorld>(listener, [this](const CharacterInWorld& event)
			{
				events.push_back((event.isReturning ? "back in world " : "world ") + std::to_string(event.character) + " " + std::to_string(event.worker) + "/" + std::to_string(event.session));
			});
			bus.Subscribe<CharacterLevelChanged>(listener, [this](const CharacterLevelChanged& event)
			{
				events.push_back("level " + std::to_string(event.character) + " " + std::to_string(event.level));
			});
			bus.Subscribe<CharacterDeleted>(listener, [this](const CharacterDeleted& event)
			{
				events.push_back("deleted " + std::to_string(event.character));
			});
			bus.Subscribe<CharacterOffline>(listener, [this](const CharacterOffline& event)
			{
				events.push_back("offline " + std::to_string(event.character) + " " + std::to_string(event.worker) + "/" + std::to_string(event.session));
			});
			bus.Subscribe<WorkerGone>(listener, [this](const WorkerGone& event) { events.push_back("gone " + std::to_string(event.worker)); });
		}

		void Enter(const uint64 character, const uint64 session, const String& name, const WorkerId worker = LocalWorker)
		{
			Tell(CharacterEntered{ character, session, { name, 1, 2, 3 } }, worker);
		}

		template<class T>
		void Tell(T message, const WorkerId worker = LocalWorker)
		{
			bus.Send(Endpoint::Worker(worker), Endpoint::Service(ServiceId::Directory), std::move(message));
			Deliver();
		}

		void Leave(const uint64 character, const uint64 session, const WorkerId worker = LocalWorker)
		{
			bus.Send(Endpoint::Worker(worker), Endpoint::Service(ServiceId::Directory), CharacterLeft{ character, session });
			Deliver();
		}

		/// Gets "<character>@<worker>", or an empty text if nobody is found.
		std::string Find(const String& name)
		{
			std::string found = "no answer";
			bus.Request(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Directory), FindCharacter{ name },
				[&found](const std::optional<CharacterFound>& answer)
				{
					REQUIRE(answer);
					found = answer->isOnline ? std::to_string(answer->character) + "@" + std::to_string(answer->worker) : std::string();
				});
			Deliver();
			return found;
		}
	};
}

TEST_CASE("News of mail reach the worker of the newest session", "[directory]")
{
	DirectoryFixture f;
	std::vector<WorkerId> told;
	for (const WorkerId worker : { LocalWorker, OtherWorker })
	{
		f.bus.Handle<MailArrived>(Endpoint::Worker(worker), [&told, worker](Endpoint, const MailArrived& message)
		{
			CHECK(message.character == 10);
			told.push_back(worker);
		});
	}

	f.Tell(NotifyMail{ 10 });
	CHECK(told.empty());

	f.Enter(10, 1, "Anna");
	f.Enter(10, 5, "Anna", OtherWorker);
	f.Tell(NotifyMail{ 10 });
	CHECK(told == std::vector<WorkerId>{ OtherWorker });
}

TEST_CASE("A character is found by name with its worker", "[directory]")
{
	DirectoryFixture f;
	f.Enter(10, 1, "Anna");
	f.Enter(20, 1, "Berta", OtherWorker);

	CHECK(f.Find("Anna") == "10@1");
	CHECK(f.Find("Berta") == "20@2");
}

TEST_CASE("Nobody is found under an unknown name", "[directory]")
{
	DirectoryFixture f;
	f.Enter(10, 1, "Anna");

	CHECK(f.Find("Berta").empty());
	CHECK(f.Find("anna").empty());
	CHECK(f.Find("").empty());
}

TEST_CASE("A character that left is not found", "[directory]")
{
	DirectoryFixture f;
	f.Enter(10, 1, "Anna");
	f.Leave(10, 1);

	CHECK(f.Find("Anna").empty());
}

TEST_CASE("The older session leaving does not take the newer one offline", "[directory]")
{
	DirectoryFixture f;
	f.Enter(10, 1, "Anna");
	f.Enter(10, 1, "Anna", OtherWorker);
	CHECK(f.Find("Anna") == "10@2");

	f.Leave(10, 1);
	CHECK(f.Find("Anna") == "10@2");
	CHECK(f.events == std::vector<std::string>{ "online Anna 10 1/1", "online Anna 10 2/1", "offline 10 1/1" });
}

TEST_CASE("The newer session leaving brings the older one back", "[directory]")
{
	DirectoryFixture f;
	f.Enter(10, 1, "Anna");
	f.Enter(10, 2, "Anna", OtherWorker);
	f.Leave(10, 2, OtherWorker);

	CHECK(f.Find("Anna") == "10@1");
	CHECK(f.events == std::vector<std::string>{ "online Anna 10 1/1", "online Anna 10 2/2", "offline 10 2/2", "online Anna 10 1/1" });
}

TEST_CASE("Only the session that left goes offline", "[directory]")
{
	DirectoryFixture f;
	f.Enter(10, 1, "Anna");
	f.Leave(10, 2);
	f.Leave(10, 1, OtherWorker);
	CHECK(f.Find("Anna") == "10@1");
	CHECK(f.events == std::vector<std::string>{ "online Anna 10 1/1" });
}

TEST_CASE("A renamed character is not found under its old name", "[directory]")
{
	DirectoryFixture f;
	f.Enter(10, 1, "Anna");
	f.Enter(10, 2, "Berta");
	CHECK(f.Find("Anna").empty());
	CHECK(f.Find("Berta") == "10@1");
}

TEST_CASE("Leaving twice is harmless", "[directory]")
{
	DirectoryFixture f;
	f.Enter(10, 1, "Anna");
	f.Leave(10, 1);
	f.Leave(10, 1);
	f.Leave(99, 5);

	CHECK(f.events == std::vector<std::string>{ "online Anna 10 1/1", "offline 10 1/1" });
	f.Enter(10, 2, "Anna");
	CHECK(f.Find("Anna") == "10@1");
}

TEST_CASE("The profile of a character arrives with it", "[directory]")
{
	DirectoryFixture f;
	CharacterProfile profile;
	f.bus.Subscribe<CharacterOnline>(Endpoint::Service(ServiceId::Channels), [&profile](const CharacterOnline& event) { profile = event.profile; });
	f.Tell(CharacterEntered{ 10, 1, { "Anna", 7, 300, 400 } });

	CHECK(profile.name == "Anna");
	CHECK(profile.level == 7);
	CHECK(profile.raceId == 300);
	CHECK(profile.classId == 400);
}

TEST_CASE("Reaching the world is announced once", "[directory]")
{
	DirectoryFixture f;
	f.Enter(10, 1, "Anna");
	f.Tell(CharacterReachedWorld{ 10, 1 });
	f.Tell(CharacterReachedWorld{ 10, 1 });

	CHECK(f.events == std::vector<std::string>{ "online Anna 10 1/1", "world 10 1/1" });
}

TEST_CASE("Only the newest session reaches the world", "[directory]")
{
	DirectoryFixture f;
	f.Tell(CharacterReachedWorld{ 10, 1 });
	f.Enter(10, 1, "Anna");
	f.Enter(10, 2, "Anna");
	f.events.clear();

	f.Tell(CharacterReachedWorld{ 10, 1 });
	f.Tell(CharacterReachedWorld{ 10, 2 }, OtherWorker);
	CHECK(f.events.empty());

	// It was in the world all the time, and now it counts again.
	f.Leave(10, 2);
	CHECK(f.events == std::vector<std::string>{ "offline 10 1/2", "online Anna 10 1/1", "world 10 1/1" });
}

TEST_CASE("A new level is announced and kept", "[directory]")
{
	DirectoryFixture f;
	f.Enter(10, 1, "Anna");
	f.Tell(CharacterLeveled{ 10, 1, 7 });
	f.Enter(10, 2, "Anna");
	f.Leave(10, 2);

	CHECK(f.events == std::vector<std::string>{ "online Anna 10 1/1", "level 10 7", "online Anna 10 1/2", "offline 10 1/2", "online Anna(7) 10 1/1" });
}

TEST_CASE("The level of a session that does not count is not announced", "[directory]")
{
	DirectoryFixture f;
	f.Tell(CharacterLeveled{ 10, 1, 7 });
	f.Enter(10, 1, "Anna");
	f.Enter(10, 2, "Anna");
	f.events.clear();
	f.Tell(CharacterLeveled{ 10, 1, 7 });
	f.Tell(CharacterLeveled{ 10, 3, 7 });

	CHECK(f.events.empty());
}

TEST_CASE("A deleted character is announced", "[directory]")
{
	DirectoryFixture f;
	f.Tell(DeleteCharacter{ 10 });
	CHECK(f.events == std::vector<std::string>{ "deleted 10" });
}

TEST_CASE("A session without a character reports nothing", "[directory]")
{
	DirectoryFixture f;
	SessionPresence presence{ f.bus, LocalWorker };
	constexpr uint64 session = 1;
	presence.ReachWorld(session);
	presence.SetLevel(session, 5);
	CHECK(f.queue.empty());

	presence.SetCharacter(session, 10, { "Anna", 4 });
	presence.ReachWorld(session);
	presence.SetLevel(session, 4);
	presence.SetLevel(session, 5);
	presence.SetLevel(session, 5);
	f.Deliver();
	CHECK(f.events == std::vector<std::string>{ "online Anna(4) 10 1/1", "world 10 1/1", "level 10 5" });
}

TEST_CASE("A session tells the directory only what changes", "[directory]")
{
	DirectoryFixture f;
	SessionPresence presence{ f.bus, LocalWorker };
	constexpr uint64 first = 1;
	constexpr uint64 second = 2;

	presence.SetCharacter(first, 10, { "Anna" });
	presence.SetCharacter(first, 10, { "Anna" });
	f.Deliver();
	CHECK(f.events.size() == 1);

	SECTION("Another character replaces the first")
	{
		presence.SetCharacter(first, 11, { "Alma" });
		f.Deliver();
		CHECK(f.Find("Anna").empty());
		CHECK(f.Find("Alma") == "11@1");
	}

	SECTION("Without a character the session is offline")
	{
		presence.ClearCharacter(first);
		presence.ClearCharacter(first);
		f.Deliver();
		CHECK(f.events.size() == 2);
		CHECK(f.Find("Anna").empty());
	}

	SECTION("A session that never had a character changes nothing")
	{
		presence.ClearCharacter(second);
		f.Deliver();
		CHECK(f.events.size() == 1);
		CHECK(f.Find("Anna") == "10@1");
	}
}

TEST_CASE("Two whispers to one player arrive in the order they were written", "[directory]")
{
	DirectoryFixture f;
	std::vector<std::string> received;
	f.bus.Answer<DeliverWhisper>(Endpoint::Worker(OtherWorker), [&received](Endpoint, const DeliverWhisper& whisper, const std::function<void(WhisperDelivered)>& answer)
	{
		received.push_back(std::to_string(whisper.sender) + ">" + std::to_string(whisper.recipient) + " " + whisper.text);
		answer({ 1 });
	});
	f.Enter(20, 1, "Berta", OtherWorker);

	std::vector<WhisperResult> results;
	const auto collect = [&results](const WhisperResult result) { results.push_back(result); };
	const String longText(512, 'x');
	SendWhisper(f.bus, Endpoint::Worker(LocalWorker), 10, "Berta", "first", collect);
	SendWhisper(f.bus, Endpoint::Worker(LocalWorker), 10, "Berta", longText, collect);
	CHECK(received.empty());
	f.Deliver();

	CHECK(received == std::vector<std::string>{ "10>20 first", "10>20 " + longText });
	CHECK(results == std::vector<WhisperResult>{ WhisperResult::Sent, WhisperResult::Sent });
}

TEST_CASE("A whisper to nobody reports NotOnline", "[directory]")
{
	DirectoryFixture f;
	std::vector<WhisperResult> results;
	SendWhisper(f.bus, Endpoint::Worker(LocalWorker), 10, "Berta", "hello", [&results](const WhisperResult result) { results.push_back(result); });
	f.Deliver();

	CHECK(results == std::vector<WhisperResult>{ WhisperResult::NotOnline });
}

TEST_CASE("A whisper without an answer reports Unavailable", "[directory]")
{
	// No directory here.
	MessageBusFixture f;
	std::vector<WhisperResult> results;
	SendWhisper(f.bus, Endpoint::Worker(LocalWorker), 10, "Berta", "hello", [&results](const WhisperResult result) { results.push_back(result); });
	f.Deliver();

	CHECK(results == std::vector<WhisperResult>{ WhisperResult::Unavailable });
}

TEST_CASE("The directory names characters that are online", "[directory]")
{
	DirectoryFixture f;
	f.Enter(10, 1, "Anna");
	f.Enter(20, 1, "Berta", OtherWorker);

	std::vector<String> names;
	f.bus.Request(Endpoint::Rest(), Endpoint::Service(ServiceId::Directory), NameCharacters{ { 20, 99, 10, 20 } }, [&names](const std::optional<CharactersNamed>& answer)
	{
		REQUIRE(answer);
		names = answer->names;
	});
	f.Deliver();
	CHECK(names == std::vector<String>{ "Berta", "", "Anna", "Berta" });
}

TEST_CASE_METHOD(DirectoryFixture, "The characters of a lost worker go offline before it is said to be gone", "[directory]")
{
	Enter(10, 1, "Anna");
	Enter(20, 1, "Bert", OtherWorker);

	// Carla has a newer session elsewhere, Dora an older one.
	Enter(30, 2, "Carla");
	Enter(30, 2, "Carla", OtherWorker);
	Enter(40, 3, "Dora", OtherWorker);
	Enter(40, 3, "Dora");
	events.clear();

	directory.RemoveWorker(LocalWorker);
	Deliver();
	REQUIRE(events.size() == 5);
	CHECK(events.back() == "gone 1");
	events.pop_back();
	const auto heard = [this](const char* const event) { return std::ranges::count(events, event) == 1; };
	CHECK(heard("offline 10 1/1"));
	CHECK(heard("offline 30 1/2"));
	CHECK(heard("offline 40 1/3"));
	CHECK(heard("online Dora 40 2/3"));

	CHECK(Find("Anna") == "");
	CHECK(Find("Bert") == "20@2");
	CHECK(Find("Carla") == "30@2");
	CHECK(Find("Dora") == "40@2");
}

TEST_CASE_METHOD(DirectoryFixture, "The characters of a worker that returned are online, which is no news", "[directory]")
{
	CharactersReturned returned;
	returned.characters.push_back({ 10, 1, { "Anna", 5, 2, 3 }, true });
	returned.characters.push_back({ 11, 2, { "Bert", 1, 2, 3 }, false });
	Tell(returned, OtherWorker);
	CHECK(events == std::vector<std::string>{ "back online Anna(5) 10 2/1", "back in world 10 2/1", "back online Bert 11 2/2" });
	CHECK(Find("Anna") == "10@2");

	events.clear();
	Tell(CharacterReachedWorld{ 11, 2 }, OtherWorker);
	Leave(10, 1, OtherWorker);
	CHECK(events == std::vector<std::string>{ "world 11 2/2", "offline 10 2/1" });
	Enter(10, 3, "Anna");
	CHECK(events.back() == "online Anna 10 1/3");
}

TEST_CASE("A worker reports the characters its sessions play now", "[directory]")
{
	MessageBusFixture f;
	std::vector<CharactersReturned> reports;
	f.bus.Handle<CharactersReturned>(Endpoint::Service(ServiceId::Directory), [&reports](Endpoint, const CharactersReturned& message) { reports.push_back(message); });
	SessionPresence presence{ f.bus, LocalWorker };
	presence.SetCharacter(1, 10, { "Anna", 1, 2, 3 });
	presence.SetCharacter(2, 11, { "Bert", 1, 2, 3 });
	presence.SetCharacter(3, 12, { "Carl", 1, 2, 3 });
	presence.ReachWorld(2);
	presence.SetLevel(2, 7);
	presence.ClearCharacter(1);
	presence.Report();
	presence.ClearCharacter(3);
	f.Deliver();

	REQUIRE(reports.size() == 1);
	const std::vector<CharactersReturned::Entry>& characters = reports[0].characters;
	REQUIRE(characters.size() == 2);
	CHECK(characters[0].character == 11);
	CHECK(characters[0].session == 2);
	CHECK(characters[0].profile.name == "Bert");
	CHECK(characters[0].profile.level == 7);
	CHECK(characters[0].profile.classId == 3);
	CHECK(characters[0].isInWorld);
	CHECK(characters[1].character == 12);
	CHECK_FALSE(characters[1].isInWorld);

	// Many come in parts, the later sessions last.
	for (uint64 session = 100; session < 600; ++session)
	{
		presence.SetCharacter(session, session, { "Many", 1, 2, 3 });
	}
	reports.clear();
	presence.Report();
	f.Deliver();
	REQUIRE(reports.size() == 3);
	CHECK(reports[0].characters.size() == 200);
	CHECK(reports[2].characters.back().session == 599);
}
