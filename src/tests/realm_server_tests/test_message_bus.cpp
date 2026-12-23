// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "message_bus_fixture.h"

#include <optional>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	/// Test messages use numbers no service has.
	constexpr MessageId GetTestId(const uint16 number)
	{
		return static_cast<MessageId>(60000 + number);
	}

	struct Note
	{
		static constexpr MessageId Id = GetTestId(1);
		uint32 number = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint32>(number); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint32>(number); }
	};

	struct Question
	{
		static constexpr MessageId Id = GetTestId(2);
		using Answer = Note;
		uint32 number = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint32>(number); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint32>(number); }
	};

	/// Writes less than it reads.
	struct CutOff
	{
		static constexpr MessageId Id = GetTestId(3);

		void Write(io::Writer& writer) const { writer << io::write<uint8>(1); }
		[[nodiscard]] bool Read(io::Reader& reader) { uint32 value = 0; return reader >> io::read<uint32>(value); }
	};

	/// Writes more than it reads.
	struct TooLong
	{
		static constexpr MessageId Id = GetTestId(4);

		void Write(io::Writer& writer) const { writer << io::write<uint32>(1); }
		[[nodiscard]] bool Read(io::Reader& reader) { uint8 value = 0; return reader >> io::read<uint8>(value); }
	};

	const Endpoint Directory = Endpoint::Service(ServiceId::Directory);
	const Endpoint Channels = Endpoint::Service(ServiceId::Channels);
	const Endpoint Worker = Endpoint::Worker(LocalWorker);
}

TEST_CASE("Endpoints are equal only for the same service or worker", "[messages]")
{
	CHECK(Endpoint::Worker(1) == Endpoint::Worker(1));
	CHECK(Endpoint::Worker(1) != Endpoint::Worker(2));
	CHECK(Endpoint::Service(ServiceId::Channels) != Endpoint::Worker(static_cast<WorkerId>(ServiceId::Channels)));
	CHECK(Endpoint::Service(ServiceId::Directory) != Endpoint::Worker(static_cast<WorkerId>(ServiceId::Directory)));
}

TEST_CASE("A message is not delivered during the call that sends it", "[messages]")
{
	MessageBusFixture f;
	std::vector<uint32> received;
	std::optional<Endpoint> from;
	f.bus.Handle<Note>(Directory, [&](const Endpoint sender, const Note& note) { from = sender; received.push_back(note.number); });

	f.bus.Send(Worker, Directory, Note{ 7 });
	CHECK(received.empty());

	f.Deliver();
	CHECK(received == std::vector<uint32>{ 7 });
	CHECK(from == Worker);
}

TEST_CASE("Messages arrive in the order they were sent, across receivers", "[messages]")
{
	MessageBusFixture f;
	std::vector<uint32> received;
	f.bus.Handle<Note>(Directory, [&](Endpoint, const Note& note) { received.push_back(note.number); });
	f.bus.Handle<Note>(Channels, [&](Endpoint, const Note& note) { received.push_back(note.number); });

	f.bus.Send(Worker, Directory, Note{ 1 });
	f.bus.Send(Worker, Channels, Note{ 2 });
	f.bus.Send(Worker, Directory, Note{ 3 });
	f.Deliver();

	CHECK(received == std::vector<uint32>{ 1, 2, 3 });
}

TEST_CASE("A message sent by a handler comes after those already waiting", "[messages]")
{
	MessageBusFixture f;
	std::vector<uint32> received;
	f.bus.Handle<Note>(Directory, [&](Endpoint, const Note& note)
	{
		received.push_back(note.number);
		if (note.number == 1)
		{
			f.bus.Send(Directory, Directory, Note{ 3 });
		}
	});

	f.bus.Send(Worker, Directory, Note{ 1 });
	f.bus.Send(Worker, Directory, Note{ 2 });
	f.Deliver();

	CHECK(received == std::vector<uint32>{ 1, 2, 3 });
}

TEST_CASE("A request gets its answer once", "[messages]")
{
	MessageBusFixture f;
	std::vector<std::optional<uint32>> answers;
	const auto collect = [&answers](const std::optional<Note>& answer) { answers.push_back(answer ? std::optional(answer->number) : std::nullopt); };

	SECTION("At once")
	{
		f.bus.Answer<Question>(Directory, [](Endpoint, const Question& question, const std::function<void(Note)>& answer)
		{
			answer(Note{ question.number + 1 });
			answer(Note{ 99 });
		});

		f.bus.Request(Worker, Directory, Question{ 1 }, collect);
		CHECK(answers.empty());
		f.Deliver();
	}

	SECTION("Later")
	{
		std::function<void(Note)> later;
		f.bus.Answer<Question>(Directory, [&later](Endpoint, const Question&, std::function<void(Note)> answer) { later = std::move(answer); });

		f.bus.Request(Worker, Directory, Question{ 1 }, collect);
		f.Deliver();
		CHECK(answers.empty());

		later(Note{ 2 });
		f.Deliver();
	}

	f.now += 10 * constants::OneSecond;
	f.bus.Update();
	f.Deliver();
	CHECK(answers == std::vector<std::optional<uint32>>{ 2 });
}

TEST_CASE("A request without an answer ends after its limit", "[messages]")
{
	MessageBusFixture f;
	std::vector<std::optional<uint32>> answers;
	std::function<void(Note)> late;
	f.bus.Answer<Question>(Directory, [&late](Endpoint, const Question&, std::function<void(Note)> answer) { late = std::move(answer); });
	f.bus.Request(Worker, Directory, Question{ 1 },
		[&answers](const std::optional<Note>& answer) { answers.push_back(answer ? std::optional(answer->number) : std::nullopt); });
	f.Deliver();

	f.now += 4999;
	f.bus.Update();
	CHECK(answers.empty());

	f.now += 1;
	f.bus.Update();
	CHECK(answers == std::vector<std::optional<uint32>>{ std::nullopt });

	late(Note{ 2 });
	f.Deliver();
	CHECK(answers.size() == 1);
}

TEST_CASE("A request nobody handles ends without an answer", "[messages]")
{
	MessageBusFixture f;
	int32 calls = 0;
	f.bus.Request(Worker, Directory, Question{ 1 }, [&calls](const std::optional<Note>& answer)
	{
		++calls;
		CHECK_FALSE(answer);
	});
	CHECK(calls == 0);

	f.Deliver();
	CHECK(calls == 1);
}

TEST_CASE("Every subscriber gets an event", "[messages]")
{
	MessageBusFixture f;
	std::vector<std::string> received;
	f.bus.Subscribe<Note>(Directory, [&](const Note& note) { received.push_back("directory " + std::to_string(note.number)); });
	f.bus.Subscribe<Note>(Channels, [&](const Note& note) { received.push_back("channels " + std::to_string(note.number)); });

	f.bus.Publish(Worker, Note{ 1 });
	CHECK(received.empty());
	f.bus.Publish(Worker, Note{ 2 });
	f.Deliver();

	CHECK(received == std::vector<std::string>{ "directory 1", "channels 1", "directory 2", "channels 2" });
}

TEST_CASE("A message that is cut off or too long is dropped", "[messages]")
{
	MessageBusFixture f;
	int32 calls = 0;
	f.bus.Handle<CutOff>(Directory, [&calls](Endpoint, const CutOff&) { ++calls; });
	f.bus.Handle<TooLong>(Directory, [&calls](Endpoint, const TooLong&) { ++calls; });

	f.bus.Send(Worker, Directory, CutOff{});
	f.bus.Send(Worker, Directory, TooLong{});
	f.Deliver();

	CHECK(calls == 0);
}

TEST_CASE("Nothing is delivered after Stop", "[messages]")
{
	MessageBusFixture f;
	int32 calls = 0;
	std::function<void(Note)> late;
	f.bus.Handle<Note>(Directory, [&calls](Endpoint, const Note&) { ++calls; });
	f.bus.Subscribe<Note>(Channels, [&calls](const Note&) { ++calls; });
	f.bus.Answer<Question>(Directory, [&late](Endpoint, const Question&, std::function<void(Note)> answer) { late = std::move(answer); });
	f.bus.Request(Worker, Directory, Question{ 1 }, [&calls](const std::optional<Note>&) { ++calls; });
	f.Deliver();

	f.bus.Send(Worker, Directory, Note{ 1 });
	f.bus.Stop();
	f.bus.Send(Worker, Directory, Note{ 2 });
	f.bus.Publish(Worker, Note{ 3 });
	f.bus.Request(Worker, Directory, Question{ 2 }, [&calls](const std::optional<Note>&) { ++calls; });
	late(Note{ 4 });
	f.Deliver();

	f.now += constants::OneMinute;
	f.bus.Update();
	f.Deliver();
	CHECK(calls == 0);
}

TEST_CASE("What is still queued when the bus is gone does nothing", "[messages]")
{
	std::vector<std::function<void()>> queue;
	int32 calls = 0;
	{
		MessageBus bus{ [&queue](std::function<void()> work) { queue.push_back(std::move(work)); }, []() { return GameTime(0); }, true };
		bus.Handle<Note>(Directory, [&calls](Endpoint, const Note&) { ++calls; });
		bus.Send(Worker, Directory, Note{ 1 });
	}

	REQUIRE(queue.size() == 1);
	queue.front()();
	CHECK(calls == 0);
}
