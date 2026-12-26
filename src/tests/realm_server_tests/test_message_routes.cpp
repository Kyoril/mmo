// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "linked_bus_fixture.h"

#include "base/signal.h"
#include "log/default_log.h"

#include <optional>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	struct Note
	{
		static constexpr MessageId Id = static_cast<MessageId>(60001);
		uint32 number = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint32>(number); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint32>(number); }
	};

	struct Question
	{
		static constexpr MessageId Id = static_cast<MessageId>(60002);
		using Answer = Note;
		uint32 number = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint32>(number); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint32>(number); }
	};

	/// A request that cannot be read on the other side.
	struct CutOffQuestion
	{
		static constexpr MessageId Id = static_cast<MessageId>(60003);
		using Answer = Note;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(1); }
		[[nodiscard]] bool Read(io::Reader& reader) { uint32 value = 0; return reader >> io::read<uint32>(value); }
	};

	const Endpoint Directory = Endpoint::Service(ServiceId::Directory);
	const Endpoint Channels = Endpoint::Service(ServiceId::Channels);
	const Endpoint First = Endpoint::Worker(LinkedBusFixture::First);
	const Endpoint Second = Endpoint::Worker(LinkedBusFixture::Second);

	using Answers = std::vector<std::optional<uint32>>;

	std::function<void(const std::optional<Note>&)> CollectIn(Answers& answers)
	{
		return [&answers](const std::optional<Note>& answer) { answers.push_back(answer ? std::optional(answer->number) : std::nullopt); };
	}

	void AnswerNext(MessageBus& bus, const Endpoint receiver)
	{
		bus.Answer<Question>(receiver, [](Endpoint, const Question& question, const std::function<void(Note)>& answer) { answer(Note{ question.number + 1 }); });
	}
}

TEST_CASE("Orders reach the other process and name their sender", "[messages][routes]")
{
	LinkedBusFixture f;
	std::vector<std::pair<Endpoint, uint32>> received;
	const auto collect = [&received](const Endpoint sender, const Note& note) { received.emplace_back(sender, note.number); };
	f.hub.bus.Handle<Note>(Directory, collect);
	f.first.bus.Handle<Note>(First, collect);
	f.second.bus.Handle<Note>(Second, collect);

	f.first.bus.Send(First, Directory, Note{ 1 });
	f.DeliverAll();
	f.hub.bus.Send(Directory, Second, Note{ 2 });
	f.DeliverAll();
	f.second.bus.Send(Second, First, Note{ 3 });
	f.DeliverAll();
	f.first.bus.Send(First, First, Note{ 4 });
	CHECK(f.firstToHub.packets.empty());
	f.DeliverAll();

	CHECK(received == std::vector<std::pair<Endpoint, uint32>>{ { First, 1 }, { Directory, 2 }, { Second, 3 }, { First, 4 } });
}

TEST_CASE("Requests are answered across processes in every direction", "[messages][routes]")
{
	LinkedBusFixture f;
	Answers answers;
	AnswerNext(f.hub.bus, Directory);
	AnswerNext(f.second.bus, Second);

	f.first.bus.Request(First, Directory, Question{ 1 }, CollectIn(answers));
	CHECK(answers.empty());
	f.DeliverAll();
	f.hub.bus.Request(Directory, Second, Question{ 10 }, CollectIn(answers));
	f.DeliverAll();
	f.first.bus.Request(First, Second, Question{ 20 }, CollectIn(answers));
	f.DeliverAll();
	CHECK(answers == Answers{ 2, 11, 21 });

	f.first.now += constants::OneMinute;
	f.first.bus.Update();
	CHECK(answers.size() == 3);
}

TEST_CASE("Two processes may use the same request number", "[messages][routes]")
{
	LinkedBusFixture f;
	Answers hubAnswers;
	Answers firstAnswers;
	std::function<void(Note)> toFirst;
	f.hub.bus.Answer<Question>(Directory, [&toFirst](Endpoint, const Question&, std::function<void(Note)> answer) { toFirst = std::move(answer); });
	f.second.bus.Answer<Question>(Second, [](Endpoint, const Question&, const std::function<void(Note)>&) {});

	f.first.bus.Request(First, Directory, Question{ 1 }, CollectIn(firstAnswers));
	f.hub.bus.Request(Directory, Second, Question{ 2 }, CollectIn(hubAnswers));
	f.DeliverAll();
	toFirst(Note{ 5 });
	f.DeliverAll();

	CHECK(firstAnswers == Answers{ 5 });
	CHECK(hubAnswers.empty());
}

TEST_CASE("A request the other process cannot take ends at once without an answer", "[messages][routes]")
{
	LinkedBusFixture f;
	Answers answers;

	SECTION("Nobody handles it")
	{
		f.first.bus.Request(First, Directory, Question{ 1 }, CollectIn(answers));
	}

	SECTION("It cannot be read")
	{
		f.hub.bus.Answer<CutOffQuestion>(Directory, [](Endpoint, const CutOffQuestion&, const std::function<void(Note)>& answer) { answer({}); });
		f.first.bus.Request(First, Directory, CutOffQuestion{}, CollectIn(answers));
	}

	SECTION("There is no way to the receiver")
	{
		f.first.bus.RemoveHubRoute();
		f.first.bus.Request(First, Directory, Question{ 1 }, CollectIn(answers));
		f.first.bus.Send(First, Directory, Note{ 1 });
		CHECK(f.firstToHub.packets.empty());
	}

	f.DeliverAll();
	CHECK(answers == Answers{ std::nullopt });
}

TEST_CASE("The services can be reached where they are, or while the route to them is connected", "[messages][routes]")
{
	const MessageBusFixture alone;
	CHECK(alone.bus.AreServicesReachable());

	LinkedBusFixture f;
	CHECK(f.hub.bus.AreServicesReachable());
	CHECK(f.first.bus.AreServicesReachable());
	f.firstToHub.isConnected = false;
	CHECK_FALSE(f.first.bus.AreServicesReachable());
	f.firstToHub.isConnected = true;
	CHECK(f.first.bus.AreServicesReachable());
	f.first.bus.RemoveHubRoute();
	CHECK_FALSE(f.first.bus.AreServicesReachable());

	// Another hub: it takes reports, but its services do not answer yet.
	f.first.bus.SetHubRoute(f.firstToHub);
	CHECK_FALSE(f.first.bus.AreServicesReachable());
	uint32 heard = 0;
	f.hub.bus.Handle<Note>(Directory, [&heard](Endpoint, const Note& note) { heard = note.number; });
	f.first.bus.Send(First, Directory, Note{ 7 });
	f.DeliverAll();
	CHECK(heard == 7);
	f.first.bus.SetServicesOpen(true);
	CHECK(f.first.bus.AreServicesReachable());
}

TEST_CASE("What has no way to its receiver is not delivered in this process", "[messages][routes]")
{
	LinkedBusFixture f;
	f.DeliverAll();
	std::vector<uint32> received;
	const auto collect = [&received](Endpoint, const Note& note) { received.push_back(note.number); };
	f.first.bus.Handle<Note>(First, collect);
	AnswerNext(f.first.bus, First);

	// Nobody registers for a service in the wrong process, but if somebody did he must not get what is for another one.
	f.first.bus.Handle<Note>(Directory, collect);
	AnswerNext(f.first.bus, Directory);
	f.first.bus.RemoveHubRoute();
	f.first.bus.RemoveWorkerRoute(LinkedBusFixture::Second);

	Answers answers;
	const Endpoint receiver = GENERATE_COPY(Directory, Second);
	f.first.bus.Send(First, receiver, Note{ 1 });
	f.first.bus.Request(First, receiver, Question{ 1 }, CollectIn(answers));
	CHECK(answers.empty());
	f.DeliverAll();
	CHECK(received.empty());
	CHECK(answers == Answers{ std::nullopt });
}

TEST_CASE("Messages without a receiver are counted, not logged one by one", "[messages][routes]")
{
	LinkedBusFixture f;
	f.first.bus.RemoveHubRoute();
	f.first.bus.RemoveWorkerRoute(LinkedBusFixture::Second);
	f.DeliverAll();
	std::vector<String> lines;
	const scoped_connection log{ g_DefaultLog.signal().connect([&lines](const LogEntry& entry) { lines.push_back(entry.message); }) };

	for (uint32 i = 0; i < 1000; ++i)
	{
		f.first.bus.Send(First, Second, Note{ i });
	}
	f.first.bus.Send(First, Directory, Note{ 1 });
	f.DeliverAll();
	CHECK(lines.empty());
	f.first.bus.Update();
	REQUIRE(lines.size() == 2);
	const bool isSecondFirst = lines[0].find("1000") != String::npos;
	CHECK(lines[isSecondFirst ? 0 : 1].find("1000") != String::npos);
	CHECK(lines[isSecondFirst ? 1 : 0].find("1000") == String::npos);

	// Nothing new, nothing to say.
	f.first.bus.Update();
	CHECK(lines.size() == 2);
}

TEST_CASE("Open requests end when the way to the receiver is gone", "[messages][routes]")
{
	LinkedBusFixture f;
	Answers toSecond;
	Answers toHub;
	std::function<void(Note)> late;
	f.second.bus.Answer<Question>(Second, [&late](Endpoint, const Question&, std::function<void(Note)> answer) { late = std::move(answer); });
	f.hub.bus.Answer<Question>(Directory, [](Endpoint, const Question&, const std::function<void(Note)>&) {});
	f.first.bus.Request(First, Second, Question{ 1 }, CollectIn(toSecond));
	f.first.bus.Request(First, Directory, Question{ 2 }, CollectIn(toHub));
	f.DeliverAll();

	f.first.bus.RemoveWorkerRoute(LinkedBusFixture::Second);
	CHECK(toSecond.empty());
	f.DeliverAll();
	CHECK(toSecond == Answers{ std::nullopt });
	CHECK(toHub.empty());

	late(Note{ 9 });
	f.first.now += constants::OneMinute;
	f.first.bus.Update();
	f.DeliverAll();
	CHECK(toSecond.size() == 1);
	CHECK(toHub == Answers{ std::nullopt });
}

TEST_CASE("What a lost worker sent last is not delivered any more", "[messages][routes]")
{
	LinkedBusFixture f;
	std::vector<uint32> received;
	f.hub.bus.Handle<Note>(Directory, [&received](Endpoint, const Note& note) { received.push_back(note.number); });
	f.hub.bus.Answer<Question>(Directory, [&received](Endpoint, const Question& question, const std::function<void(Note)>&) { received.push_back(question.number); });
	Answers answers;
	f.first.bus.Send(First, Directory, Note{ 1 });
	f.first.bus.Request(First, Directory, Question{ 2 }, CollectIn(answers));
	f.second.bus.Send(Second, Directory, Note{ 3 });
	f.first.Deliver();
	f.firstToHub.DeliverTo(f.hub.bus);
	f.secondToHub.DeliverTo(f.hub.bus);

	// Whoever cleans up after it is told now.
	f.hub.bus.RemoveWorkerRoute(LinkedBusFixture::First);
	f.DeliverAll();
	CHECK(received == std::vector<uint32>{ 3 });
}

TEST_CASE("Losing the hub ends the requests to it, not those to workers", "[messages][routes]")
{
	LinkedBusFixture f;
	Answers toHub;
	Answers toSecond;
	Answers toItself;
	f.hub.bus.Answer<Question>(Directory, [](Endpoint, const Question&, const std::function<void(Note)>&) {});
	f.second.bus.Answer<Question>(Second, [](Endpoint, const Question&, const std::function<void(Note)>&) {});
	f.first.bus.Answer<Question>(First, [](Endpoint, const Question&, const std::function<void(Note)>&) {});
	f.first.bus.Request(First, Directory, Question{ 1 }, CollectIn(toHub));
	f.first.bus.Request(First, Second, Question{ 2 }, CollectIn(toSecond));
	f.first.bus.Request(First, First, Question{ 3 }, CollectIn(toItself));
	f.DeliverAll();

	f.first.bus.RemoveHubRoute();
	f.DeliverAll();
	CHECK(toHub == Answers{ std::nullopt });
	CHECK(toSecond.empty());
	CHECK(toItself.empty());
}

TEST_CASE("An answer for a process that is gone goes nowhere", "[messages][routes]")
{
	LinkedBusFixture f;
	Answers firstAnswers;
	Answers hubAnswers;
	std::function<void(Note)> late;
	f.hub.bus.Answer<Question>(Directory, [&late](Endpoint, const Question&, std::function<void(Note)> answer) { late = std::move(answer); });
	f.second.bus.Answer<Question>(Second, [](Endpoint, const Question&, const std::function<void(Note)>&) {});
	f.first.bus.Request(First, Directory, Question{ 1 }, CollectIn(firstAnswers));
	// Has the same number as the request of the first worker.
	f.hub.bus.Request(Directory, Second, Question{ 1 }, CollectIn(hubAnswers));
	f.DeliverAll();

	f.hub.bus.RemoveWorkerRoute(LinkedBusFixture::First);
	late(Note{ 9 });
	f.DeliverAll();
	CHECK(firstAnswers.empty());
	CHECK(hubAnswers.empty());
}

TEST_CASE("Only the one who was asked can answer", "[messages][routes]")
{
	LinkedBusFixture f;
	Answers answers;
	f.hub.bus.Answer<Question>(Directory, [](Endpoint, const Question&, const std::function<void(Note)>&) {});
	f.first.bus.Request(First, Directory, Question{ 1 }, CollectIn(answers));
	f.DeliverAll();

	f.first.bus.Receive({ MessageKind::NoAnswer, Second, First, Question::Id, 1, {} });
	f.DeliverAll();
	CHECK(answers.empty());
}

TEST_CASE("An event reaches every subscriber once, and only links with a subscription", "[messages][routes]")
{
	LinkedBusFixture f;
	std::vector<std::string> received;
	f.hub.bus.Subscribe<Note>(Channels, [&received](const Note& note) { received.push_back("hub " + std::to_string(note.number)); });
	f.first.bus.Subscribe<Note>(First, [&received](const Note& note) { received.push_back("first " + std::to_string(note.number)); });
	f.first.bus.Subscribe<Note>(First, [&received](const Note& note) { received.push_back("first again " + std::to_string(note.number)); });
	CHECK(f.firstToHub.packets.size() == 1);
	f.DeliverAll();

	f.hub.bus.Publish(Directory, Note{ 1 });
	CHECK(f.hubToFirst.packets.size() == 1);
	CHECK(f.hubToSecond.packets.empty());
	f.hub.bus.Publish(Directory, Question{ 1 });
	CHECK(f.hubToFirst.packets.size() == 1);
	f.DeliverAll();
	CHECK(received == std::vector<std::string>{ "hub 1", "first 1", "first again 1" });

	// A worker that is gone, and later another one with the same way, has no subscriptions.
	f.hub.bus.RemoveWorkerRoute(LinkedBusFixture::First);
	f.hub.bus.AddWorkerRoute(LinkedBusFixture::First, f.hubToFirst);
	f.hub.bus.Publish(Directory, Note{ 2 });
	CHECK(f.hubToFirst.packets.empty());
}

TEST_CASE("Who subscribes and then asks misses no change", "[messages][routes]")
{
	LinkedBusFixture f;
	uint32 state = 1;
	std::vector<uint32> known;
	f.hub.bus.Answer<Question>(Directory, [&](Endpoint, const Question&, const std::function<void(Note)>& answer)
	{
		answer(Note{ state });
		// Changes right after the answer.
		f.hub.bus.Publish(Directory, Note{ ++state });
	});

	f.first.bus.Subscribe<Note>(First, [&known](const Note& note) { known.push_back(note.number); });
	f.first.bus.Request(First, Directory, Question{}, [&known](const std::optional<Note>& answer) { known.push_back(answer.value().number); });
	f.DeliverAll();
	CHECK(known == std::vector<uint32>{ 1, 2 });
}

TEST_CASE("Subscriptions from before the way to the hub are passed on, those of a lost worker are not", "[messages][routes]")
{
	MessageBusFixture hub;
	MessageBusFixture worker;
	TestRoute toHub;
	TestRoute toWorker;
	hub.bus.SetHub();
	worker.bus.Subscribe<Note>(First, [](const Note&) {});
	worker.bus.SetHubRoute(toHub);
	toHub.DeliverTo(hub.bus);

	SECTION("The worker is there")
	{
		hub.bus.AddWorkerRoute(LinkedBusFixture::First, toWorker);
		hub.Deliver();
		hub.bus.Publish(Directory, Note{ 1 });
		CHECK(toWorker.packets.size() == 1);
	}

	SECTION("The worker is gone when its subscription is delivered")
	{
		hub.Deliver();
		hub.bus.AddWorkerRoute(LinkedBusFixture::First, toWorker);
		hub.bus.Publish(Directory, Note{ 1 });
		CHECK(toWorker.packets.empty());
	}
}

TEST_CASE("Orders, requests and events of one process arrive in their order", "[messages][routes]")
{
	LinkedBusFixture f;
	std::vector<uint32> received;
	f.first.bus.Handle<Note>(First, [&received](Endpoint, const Note& note) { received.push_back(note.number); });
	f.first.bus.Subscribe<Note>(First, [&received](const Note& note) { received.push_back(note.number); });
	f.first.bus.Answer<Question>(First, [&received](Endpoint, const Question& question, const std::function<void(Note)>&) { received.push_back(question.number); });
	f.DeliverAll();

	f.hub.bus.Send(Directory, First, Note{ 1 });
	f.hub.bus.Publish(Channels, Note{ 2 });
	f.hub.bus.Request(Directory, First, Question{ 3 }, [](const std::optional<Note>&) {});
	f.hub.bus.Publish(Directory, Note{ 4 });
	f.hub.bus.Send(Channels, First, Note{ 5 });
	f.DeliverAll();

	CHECK(received == std::vector<uint32>{ 1, 2, 3, 4, 5 });
}

TEST_CASE("After Stop nothing goes out and nobody is called", "[messages][routes]")
{
	LinkedBusFixture f;
	Answers answers;
	int32 calls = 0;
	f.first.bus.Handle<Note>(First, [&calls](Endpoint, const Note&) { ++calls; });
	f.hub.bus.Answer<Question>(Directory, [](Endpoint, const Question&, const std::function<void(Note)>&) {});
	f.first.bus.Request(First, Directory, Question{ 1 }, CollectIn(answers));
	f.DeliverAll();
	f.hub.bus.Send(Directory, First, Note{ 1 });

	f.first.bus.Stop();
	f.first.bus.Send(First, Directory, Note{ 1 });
	f.first.bus.RemoveHubRoute();
	f.DeliverAll();
	CHECK(f.firstToHub.packets.empty());
	CHECK(answers.empty());
	CHECK(calls == 0);
}

TEST_CASE("A process knows its workers", "[messages][routes]")
{
	LinkedBusFixture f;
	CHECK(f.hub.bus.GetWorkers() == std::vector<WorkerId>{ 1, 2 });
	CHECK(f.second.bus.GetWorkers() == std::vector<WorkerId>{ 1, 2 });
	CHECK(f.second.bus.GetWorker() == Second);
	CHECK(MessageBusFixture{}.bus.GetWorkers() == std::vector<WorkerId>{ LocalWorker });

	f.hub.bus.RemoveWorkerRoute(LinkedBusFixture::First);
	CHECK(f.hub.bus.GetWorkers() == std::vector<WorkerId>{ 2 });
}

TEST_CASE("A message between processes with unknown parts is refused", "[messages][routes]")
{
	const RemoteMessage message{ MessageKind::Request, First, Directory, Question::Id, 7, { 'a', 'b' } };
	std::vector<char> buffer;
	io::VectorSink sink{ buffer };
	io::Writer writer{ sink };
	message.Write(writer);

	const auto read = [](const std::vector<char>& content) -> std::optional<RemoteMessage>
	{
		io::MemorySource source{ content.data(), content.data() + content.size() };
		io::Reader reader{ source };
		RemoteMessage result;
		return result.Read(reader) ? std::optional(result) : std::nullopt;
	};

	const std::optional<RemoteMessage> copy = read(buffer);
	REQUIRE(copy);
	CHECK(copy->kind == message.kind);
	CHECK(copy->sender == message.sender);
	CHECK(copy->receiver == message.receiver);
	CHECK(copy->id == message.id);
	CHECK(copy->request == message.request);
	CHECK(copy->payload == message.payload);

	// The kind of the message, the kind of the sender, the kind and the number of the receiver.
	for (const size_t position : { 0, 1, 4, 5 })
	{
		CAPTURE(position);
		std::vector<char> broken = buffer;
		broken[position] = 100;
		CHECK_FALSE(read(broken));
	}

	buffer.pop_back();
	CHECK_FALSE(read(buffer));
}
