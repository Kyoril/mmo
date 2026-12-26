// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "message_bus_fixture.h"

#include "realm_server/services/channels/channel_service.h"
#include "realm_server/services/directory/directory_messages.h"

#include "game/chat_channel_flags.h"
#include "game_protocol/game_protocol.h"

#include <map>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	constexpr WorkerId OtherWorker = 2;
	constexpr uint32 General = 1;
	constexpr uint32 Trade = 2;
	constexpr uint32 Raids = 3;

	/// Keeps the stored states like the table does.
	struct MemoryChannelDatabase final : IChatChannelDatabase
	{
		std::map<uint64, std::map<uint32, uint8>> states;
		int32 writes = 0;
		bool fails = false;

		std::optional<std::vector<CharacterChannelState>> LoadCharacterChannelStates(const uint64 characterId) override
		{
			if (fails)
			{
				return std::nullopt;
			}

			std::vector<CharacterChannelState> result;
			for (const auto& [channel, status] : states[characterId])
			{
				result.push_back({ channel, status });
			}
			return result;
		}

		void SetCharacterChannelState(const uint64 characterId, const uint32 channelId, const uint8 status) override
		{
			++writes;
			states[characterId][channelId] = status;
		}

		// Part of the interface, but nothing the channels use.
		void SetCharacterGmFlags(uint64, uint8) override {}
	};

	struct ChannelFixture : MessageBusFixture
	{
		MemoryChannelDatabase database;

		/// Answers of the database that have not arrived yet, if they are held back.
		std::vector<std::function<void()>> held;
		bool holdsAnswers = false;

		AsyncChatChannelDatabase asyncDatabase{
			[this](uint64, std::function<void(IChatChannelDatabase&)> work) { work(database); },
			[this](std::function<void()> result) { holdsAnswers ? held.push_back(std::move(result)) : queue.push_back(std::move(result)); } };

		ChannelService channels;

		/// What the workers were told, in readable form, each starting with the worker.
		std::vector<std::string> log;

		explicit ChannelFixture(const uint32 roomSize = 0)
			: channels(bus, asyncDatabase, {
				{ General, "General", chat_channel_flags::JoinByDefault },
				{ Trade, "Trade", chat_channel_flags::JoinByDefault },
				{ Raids, "Raids", 0 } }, roomSize)
		{
			for (const WorkerId worker : { LocalWorker, OtherWorker })
			{
				const std::string prefix = std::to_string(worker) + ": ";
				bus.Handle<ChannelsEntered>(Endpoint::Worker(worker), [this, prefix](Endpoint, const ChannelsEntered& message)
				{
					std::string line = prefix + std::to_string(message.character) + "/" + std::to_string(message.session) + " in";
					for (const ChannelEntry& entry : message.channels)
					{
						line += " " + entry.name + "#" + std::to_string(entry.channel) + "." + std::to_string(entry.room) + "f" + std::to_string(entry.flags);
					}
					log.push_back(line);
				});
				bus.Handle<ChannelChanged>(Endpoint::Worker(worker), [this, prefix](Endpoint, const ChannelChanged& message)
				{
					const char* const kinds[] = { "joined", "left", "unknown", "already in" };
					log.push_back(prefix + std::to_string(message.character) + "/" + std::to_string(message.session) + " " + kinds[message.kind] + " "
						+ message.entry.name + "#" + std::to_string(message.entry.channel));
				});
				bus.Handle<ChannelTexts>(Endpoint::Worker(worker), [this, prefix](Endpoint, const ChannelTexts& message)
				{
					std::string line = prefix + "#" + std::to_string(message.channel) + "." + std::to_string(message.room);
					for (const ChannelText& text : message.texts)
					{
						line += " " + std::to_string(text.sender) + ":" + text.text;
					}
					log.push_back(line);
				});
			}
		}

		template<class T>
		void Send(T message, const WorkerId worker = LocalWorker)
		{
			bus.Send(Endpoint::Worker(worker), Endpoint::Service(ServiceId::Channels), std::move(message));
			Deliver();
		}

		void Enter(const uint64 character, const uint64 session = 1, const WorkerId worker = LocalWorker)
		{
			Send(EnterChannels{ character, session, 0, 0 }, worker);
		}

		void GoOffline(const uint64 character, const uint64 session = 1, const WorkerId worker = LocalWorker)
		{
			bus.Publish(Endpoint::Service(ServiceId::Directory), CharacterOffline{ character, worker, session });
			Deliver();
		}

		void ReleaseAnswers()
		{
			for (auto& answer : std::exchange(held, {}))
			{
				queue.push_back(std::move(answer));
			}
			Deliver();
		}

		/// Lets the service deliver what was written.
		/// @returns What the workers were told by it.
		std::vector<std::string> Flush()
		{
			log.clear();
			channels.Flush();
			Deliver();
			return log;
		}
	};

	using Lines = std::vector<std::string>;
}

TEST_CASE("Entering gives the default channels and the stored ones", "[channels]")
{
	ChannelFixture f;
	f.Enter(10, 7);
	CHECK(f.log == Lines{ "1: 10/7 in General#1.0f1 Trade#2.0f1" });

	f.log.clear();
	f.database.states[11][Raids] = 1;
	f.database.states[11][999] = 1;
	f.Enter(11);
	CHECK(f.log == Lines{ "1: 11/1 in General#1.0f1 Trade#2.0f1 Raids#3.0f0" });
	CHECK(f.database.writes == 0);
}

TEST_CASE("A channel the character left stays left", "[channels]")
{
	ChannelFixture f;
	f.database.states[10][Trade] = 0;
	f.Enter(10);
	CHECK(f.log == Lines{ "1: 10/1 in General#1.0f1" });
}

TEST_CASE("Without an answer of the database the default channels are used", "[channels]")
{
	ChannelFixture f;
	f.database.fails = true;
	f.Enter(10);
	CHECK(f.log == Lines{ "1: 10/1 in General#1.0f1 Trade#2.0f1" });
}

TEST_CASE("A character that went offline while loading is in no channel", "[channels]")
{
	ChannelFixture f;
	f.Enter(11);
	f.holdsAnswers = true;
	f.log.clear();
	f.Enter(10);
	f.GoOffline(10);
	f.ReleaseAnswers();
	CHECK(f.log.empty());

	// Nothing says that it is there: what it writes reaches nobody.
	f.Send(SayInChannel{ 10, General, "ghost" });
	CHECK(f.Flush().empty());
}

TEST_CASE("A new login while the old one is loading gets one list", "[channels]")
{
	ChannelFixture f;
	f.holdsAnswers = true;
	f.Enter(10, 1);

	SECTION("With another session")
	{
		f.Enter(10, 2);
		f.ReleaseAnswers();
		CHECK(f.log == Lines{ "1: 10/2 in General#1.0f1 Trade#2.0f1" });
	}

	SECTION("With the same session")
	{
		f.GoOffline(10, 1);
		f.Enter(10, 1);
		f.ReleaseAnswers();
		CHECK(f.log == Lines{ "1: 10/1 in General#1.0f1 Trade#2.0f1" });
	}
}

TEST_CASE("The older session going offline keeps the newer one in its rooms", "[channels]")
{
	ChannelFixture f;
	f.Enter(10, 1);
	f.Enter(10, 1, OtherWorker);
	f.GoOffline(10, 1);

	f.Send(SayInChannel{ 10, General, "hello" }, OtherWorker);
	CHECK(f.Flush() == Lines{ "2: #1.0 10:hello" });
}

TEST_CASE("A late end of an older session on the same worker is ignored", "[channels]")
{
	ChannelFixture f;
	f.Enter(10, 1);
	f.Enter(10, 2);
	f.GoOffline(10, 1);

	f.Send(SayInChannel{ 10, General, "hello" });
	CHECK(f.Flush() == Lines{ "1: #1.0 10:hello" });
}

TEST_CASE("Joining by name ignores case and is stored", "[channels]")
{
	ChannelFixture f;
	f.Enter(10);
	f.log.clear();
	f.Send(JoinChannel{ 10, "rAIDS" });

	CHECK(f.log == Lines{ "1: 10/1 joined Raids#3" });
	CHECK(f.database.states[10] == std::map<uint32, uint8>{ { Raids, 1 } });

	f.Send(SayInChannel{ 10, Raids, "hello" });
	CHECK(f.Flush() == Lines{ "1: #3.0 10:hello" });
}

TEST_CASE("Joining twice reports AlreadyMember and stores nothing", "[channels]")
{
	ChannelFixture f;
	f.Enter(10);
	f.log.clear();
	f.Send(JoinChannel{ 10, "General" });

	CHECK(f.log == Lines{ "1: 10/1 already in General#1" });
	CHECK(f.database.writes == 0);
}

TEST_CASE("An unknown channel reports DoesNotExist", "[channels]")
{
	ChannelFixture f;
	f.Enter(10);
	f.log.clear();
	f.Send(JoinChannel{ 10, "Nowhere" });
	f.Send(JoinChannel{ 10, "Gen" });

	CHECK(f.log == Lines{ "1: 10/1 unknown Nowhere#0", "1: 10/1 unknown Gen#0" });
	CHECK(f.database.writes == 0);
}

TEST_CASE("Leaving is stored and ends the messages", "[channels]")
{
	ChannelFixture f;
	f.Enter(10);
	f.Enter(20, 1, OtherWorker);
	f.log.clear();
	f.Send(LeaveChannel{ 10, General });
	f.Send(LeaveChannel{ 10, General });

	CHECK(f.log == Lines{ "1: 10/1 left General#1" });
	CHECK(f.database.states[10] == std::map<uint32, uint8>{ { General, 0 } });
	CHECK(f.database.writes == 1);

	f.Send(SayInChannel{ 20, General, "anybody?" }, OtherWorker);
	CHECK(f.Flush() == Lines{ "2: #1.0 20:anybody?" });
}

TEST_CASE("Who is not in the channel cannot write to it", "[channels]")
{
	ChannelFixture f;
	f.Enter(10);
	f.Send(SayInChannel{ 10, Raids, "not a member" });
	f.Send(SayInChannel{ 10, 999, "no such channel" });
	f.Send(SayInChannel{ 77, General, "not online" });

	CHECK(f.Flush().empty());
}

TEST_CASE("A room gets its texts in order, once per worker", "[channels]")
{
	ChannelFixture f;
	f.Enter(10);
	f.Enter(11);
	f.Enter(20, 1, OtherWorker);
	f.Send(SayInChannel{ 10, General, "one" });
	f.Send(SayInChannel{ 20, General, "two" }, OtherWorker);

	CHECK(f.Flush() == Lines{ "1: #1.0 10:one 20:two", "2: #1.0 10:one 20:two" });
	CHECK(f.Flush().empty());
}

TEST_CASE("A text stays in its room", "[channels]")
{
	ChannelFixture f{ 2 };
	f.Enter(10);
	f.Enter(11);
	f.Enter(20, 1, OtherWorker);
	f.Send(SayInChannel{ 10, General, "first room" });
	f.Send(SayInChannel{ 20, General, "second room" }, OtherWorker);

	CHECK(f.Flush() == Lines{ "1: #1.0 10:first room", "2: #1.1 20:second room" });
}

TEST_CASE("Texts of a closed room do not reach the next one with its number", "[channels]")
{
	ChannelFixture f{ 1 };
	f.Enter(10);
	f.Enter(11);
	f.Send(SayInChannel{ 11, General, "old" });
	f.GoOffline(11);
	f.Enter(12);

	CHECK(f.Flush().empty());
}

TEST_CASE("A returned member keeps its rooms", "[channels]")
{
	ChannelFixture f{ 1 };
	f.database.states[10][Raids] = 1;
	f.Send(EnterChannels{ 10, 1, 0, 0, { { General, 3 } } });
	f.Send(EnterChannels{ 20, 1, 0, 0, { { General, 3 }, { Trade, 0 }, { 999, 0 } } }, OtherWorker);
	CHECK(f.log.empty());

	f.Send(SayInChannel{ 10, General, "hi" });
	f.Send(SayInChannel{ 10, Raids, "nobody" });
	CHECK(f.Flush() == Lines{ "1: #1.3 10:hi", "2: #1.3 10:hi" });

	// Who comes later gets a place where there is one.
	f.log.clear();
	f.Enter(30);
	CHECK(f.log == Lines{ "1: 30/1 in General#1.0f1 Trade#2.1f1" });

	f.GoOffline(20, 1, OtherWorker);
	f.Send(SayInChannel{ 10, General, "alone" });
	CHECK(f.Flush() == Lines{ "1: #1.3 10:alone" });
}
