// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "message_bus_fixture.h"

#include "realm_server/services/directory/directory_service.h"
#include "realm_server/sessions/session_presence.h"
#include "realm_server/sessions/whisper.h"

#include <string>
#include <vector>

using namespace mmo;

namespace
{
	constexpr WorkerId OtherWorker = 2;

	struct DirectoryFixture : MessageBusFixture
	{
		DirectoryService directory{ bus };

		/// What the directory published, in readable form.
		std::vector<std::string> events;

		DirectoryFixture()
		{
			const Endpoint listener = Endpoint::Service(ServiceId::Channels);
			bus.Subscribe<CharacterOnline>(listener, [this](const CharacterOnline& event)
			{
				events.push_back("online " + event.name + " " + std::to_string(event.character) + " " + std::to_string(event.worker) + "/" + std::to_string(event.session));
			});
			bus.Subscribe<CharacterOffline>(listener, [this](const CharacterOffline& event)
			{
				events.push_back("offline " + std::to_string(event.character) + " " + std::to_string(event.worker) + "/" + std::to_string(event.session));
			});
		}

		void Enter(const uint64 character, const uint64 session, const String& name, const WorkerId worker = LocalWorker)
		{
			bus.Send(Endpoint::Worker(worker), Endpoint::Service(ServiceId::Directory), CharacterEntered{ character, session, name });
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

TEST_CASE("A session tells the directory only what changes", "[directory]")
{
	DirectoryFixture f;
	SessionPresence presence{ f.bus, LocalWorker };
	const uint64 first = presence.AddSession();
	const uint64 second = presence.AddSession();
	CHECK(first != 0);
	CHECK(first != second);

	presence.SetCharacter(first, 10, "Anna");
	presence.SetCharacter(first, 10, "Anna");
	f.Deliver();
	CHECK(f.events.size() == 1);

	SECTION("Another character replaces the first")
	{
		presence.SetCharacter(first, 11, "Alma");
		f.Deliver();
		CHECK(f.Find("Anna").empty());
		CHECK(f.Find("Alma") == "11@1");
	}

	SECTION("Without a character the session is offline")
	{
		presence.ClearCharacter(first);
		presence.ClearCharacter(first);
		presence.RemoveSession(first);
		f.Deliver();
		CHECK(f.events.size() == 2);
		CHECK(f.Find("Anna").empty());
	}

	SECTION("A session that ends takes its character offline")
	{
		presence.RemoveSession(first);
		presence.RemoveSession(second);
		f.Deliver();
		CHECK(f.events.size() == 2);
		CHECK(f.Find("Anna").empty());
	}
}

TEST_CASE("Two whispers to one player arrive in the order they were written", "[directory]")
{
	DirectoryFixture f;
	std::vector<std::string> received;
	f.bus.Handle<DeliverWhisper>(Endpoint::Worker(OtherWorker), [&received](Endpoint, const DeliverWhisper& whisper)
	{
		received.push_back(std::to_string(whisper.sender) + ">" + std::to_string(whisper.recipient) + " " + whisper.text);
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
