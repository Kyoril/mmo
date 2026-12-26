// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "fake_timers.h"
#include "linked_bus_fixture.h"
#include "memory_hub_database.h"
#include "mock_databases.h"

#include "game/shutdown_countdown.h"
#include "game/time_of_day.h"
#include "realm_server/services/operations/operations_service.h"

using namespace mmo;

namespace
{
	constexpr Endpoint Caller = Endpoint::Worker(LocalWorker);
	constexpr Endpoint Operations = Endpoint::Service(ServiceId::Operations);
	constexpr GameTime Noon = 12 * constants::OneHour;

	struct FailingMotdDatabase final : IMOTDDatabase
	{
		std::optional<String> stored;
		bool fails = false;

		std::optional<String> GetMessageOfTheDay() override { return stored; }

		void SetMessageOfTheDay(const std::string& motd) override
		{
			if (fails)
			{
				throw std::runtime_error("The database is gone");
			}
			stored = motd;
		}
	};

	/// Writes down everything the nodes are told and the service signals, in order.
	struct OperationsFixture : MessageBusFixture, IRealmNodes
	{
		FailingMotdDatabase database;
		std::vector<std::function<void()>> databaseWork;
		MemoryHubDatabaseFixture hub;
		std::unique_ptr<HubRecords> records;
		uint64 systemSeconds = 5000;
		AsyncMOTDDatabase asyncDatabase{
			[this](uint64, std::function<void(IMOTDDatabase&)> work) { databaseWork.push_back([this, work = std::move(work)]() { work(database); }); },
			[](const std::function<void()>& result) { result(); } };
		FakeTimers timers;
		GameTime systemTime = Noon;
		std::vector<String> log;
		std::unique_ptr<OperationsService> service;

		/// Whether the worker answers StopSessions.
		bool workerAnswers = true;

		/// @param last What the last hub left behind, and how many seconds ago it was there.
		explicit OperationsFixture(const HubStateData& last = {}, const uint64 away = 0)
		{
			hub.database.state = last;
			systemSeconds += away;
			records = std::make_unique<HubRecords>(hub.hubDatabase, true);
			records->Load();
			hub.RunDatabase();
			service = std::make_unique<OperationsService>(bus, asyncDatabase, *this, "Haven", *records, timers.Clock(), timers.Scheduler(), [this]() { return systemTime; }, [this]() { return systemSeconds; });
			if (last.members.empty())
			{
				service->Open();
			}
			service->stopping.connect([this]() { log.emplace_back("stopping"); });
			service->nodesStopped.connect([this]() { log.emplace_back("nodes stopped"); });

			bus.Subscribe<MotdChanged>(Caller, [this](const MotdChanged& event) { log.push_back("motd " + event.text); });
			bus.Subscribe<TimeOfDayChanged>(Caller, [this](const TimeOfDayChanged& event) { log.push_back("time " + std::to_string(event.timeOfDay / constants::OneHour)); });
			bus.Subscribe<ShutdownAnnounced>(Caller, [this](const ShutdownAnnounced& event)
			{
				log.push_back(event.seconds == ShutdownCountdownCancelled ? "cancelled" : "shutdown in " + std::to_string(event.seconds));
			});
			bus.Subscribe<SubsystemSwitched>(Caller, [this](const SubsystemSwitched& event)
			{
				log.push_back("switched " + std::to_string(event.id) + (event.isEnabled ? " on" : " off"));
			});
			bus.Answer<StopSessions>(Caller, [this](Endpoint, const StopSessions&, const std::function<void(SessionsStopped)>& answer)
			{
				log.emplace_back("stop sessions");
				if (workerAnswers)
				{
					answer({});
				}
			});
		}

		void SendTimeOfDay(const GameTime timeOfDay, const uint32 transitionMs) override
		{
			log.push_back("nodes: time " + std::to_string(timeOfDay / constants::OneHour) + " in " + std::to_string(transitionMs));
		}

		void SwitchSubsystem(const game::Subsystem subsystem, const bool isEnabled) override
		{
			log.push_back("nodes: " + std::to_string(subsystem) + (isEnabled ? " on" : " off"));
		}

		void SendTimeOfDayTo(const NodeId node, const GameTime timeOfDay) override
		{
			log.push_back("node " + std::to_string(node) + ": time " + std::to_string(timeOfDay / constants::OneHour));
		}

		void SwitchSubsystemOf(const NodeId node, const game::Subsystem subsystem, const bool isEnabled) override
		{
			log.push_back("node " + std::to_string(node) + ": " + std::to_string(subsystem) + (isEnabled ? " on" : " off"));
		}

		void StopAll() override { log.emplace_back("nodes: stop"); }

		void RunDatabase()
		{
			for (const auto& work : std::exchange(databaseWork, {}))
			{
				work();
			}
			Deliver();
		}

		/// Sends a request and delivers everything.
		template<class T>
		std::optional<typename T::Answer> Ask(T request)
		{
			std::optional<typename T::Answer> result;
			bus.Request<T>(Caller, Operations, std::move(request), [&result](const std::optional<typename T::Answer>& answer) { result = answer; });
			Deliver();
			return result;
		}

		RealmStateKnown State() { return Ask(AskRealmState{}).value(); }

		void AdvanceSeconds(const uint32 seconds)
		{
			timers.AdvanceTo(timers.now + seconds * constants::OneSecond);
			Deliver();
		}

		/// Gets what the next hub finds after a crash. A world node is still there.
		HubStateData Crash()
		{
			hub.RunDatabase();
			HubStateData state = hub.database.state;
			state.members.push_back({ LinkKind::Node, 3, "Node" });
			return state;
		}

		std::vector<String> TakeLog() { return std::exchange(log, {}); }
	};

	using Lines = std::vector<String>;
	const String PetsId = std::to_string(game::subsystem::Pets);
	const String GuildId = std::to_string(game::subsystem::Guild);
}

TEST_CASE("The message of the day changes once it is stored", "[operations_service]")
{
	OperationsFixture f;
	f.database.stored = "Old";
	f.RunDatabase();
	REQUIRE(f.State().motd == "Old");
	// Whoever asked before it was loaded got the default one.
	CHECK(f.TakeLog() == Lines{ "motd Old" });

	std::optional<MotdStored> answer;
	f.bus.Request<SetMotd>(Caller, Operations, { "New" }, [&answer](const std::optional<MotdStored>& stored) { answer = stored; });
	f.Deliver();
	CHECK_FALSE(answer);
	CHECK(f.State().motd == "Old");
	CHECK(f.TakeLog().empty());

	SECTION("Stored")
	{
		f.RunDatabase();
		REQUIRE(answer);
		CHECK(answer->isStored == 1);
		CHECK(f.State().motd == "New");
		CHECK(f.TakeLog() == Lines{ "motd New" });
	}

	SECTION("The database fails")
	{
		f.database.fails = true;
		f.RunDatabase();
		REQUIRE(answer);
		CHECK(answer->isStored == 0);
		CHECK(f.State().motd == "Old");
		CHECK(f.TakeLog().empty());
	}
}

TEST_CASE("A changed time of day reaches nodes and workers", "[operations_service]")
{
	OperationsFixture f;
	CHECK(f.State().isTimeOverridden == 0);

	const auto changed = f.Ask(ChangeTimeOfDay{ 0, 20 * constants::OneHour, 3000 });
	REQUIRE(changed);
	CHECK(changed->timeOfDay == 20 * constants::OneHour);
	CHECK(changed->systemTimeOfDay == Noon);
	CHECK(changed->offset == 8 * constants::OneHour);
	CHECK(changed->isTimeOverridden == 1);
	CHECK(f.TakeLog() == Lines{ "nodes: time 20 in 3000", "time 20" });

	SECTION("The transition has a limit")
	{
		f.Ask(ChangeTimeOfDay{ 0, constants::OneHour, MaxTimeOfDayTransitionMs + 1 });
		CHECK(f.TakeLog() == Lines{ "nodes: time 1 in " + std::to_string(MaxTimeOfDayTransitionMs), "time 1" });
	}

	SECTION("Reset")
	{
		const auto reset = f.Ask(ChangeTimeOfDay{ 1, 5 * constants::OneHour, 0 });
		REQUIRE(reset);
		CHECK(reset->timeOfDay == Noon);
		CHECK(reset->isTimeOverridden == 0);
		CHECK(f.TakeLog() == Lines{ "nodes: time 12 in 0", "time 12" });
	}
}

TEST_CASE("A shutdown logs the players out before it stops the nodes", "[operations_service]")
{
	OperationsFixture f;
	const auto ordered = f.Ask(ScheduleShutdown{ 20 });
	REQUIRE(ordered);
	CHECK(ordered->isDone == 1);
	CHECK(ordered->shutdown == ShutdownState::None);
	CHECK(f.State().shutdown == ShutdownState::Pending);
	CHECK(f.State().remainingSeconds == 20);
	CHECK(f.TakeLog() == Lines{ "shutdown in 20" });

	f.AdvanceSeconds(5);
	CHECK(f.TakeLog() == Lines{ "shutdown in 15" });
	CHECK(f.State().remainingSeconds == 15);

	SECTION("The worker answers")
	{
		f.AdvanceSeconds(15);
		CHECK(f.TakeLog() == Lines{ "stopping", "stop sessions", "nodes: stop", "nodes stopped" });
	}

	SECTION("The worker does not answer")
	{
		f.workerAnswers = false;
		f.AdvanceSeconds(15);
		CHECK(f.TakeLog() == Lines{ "stopping", "stop sessions" });

		f.now += DefaultRequestLimit;
		f.bus.Update();
		f.Deliver();
		CHECK(f.TakeLog() == Lines{ "nodes: stop", "nodes stopped" });
	}

	SECTION("Nothing changes any more once it is due")
	{
		f.AdvanceSeconds(15);
		f.TakeLog();
		const auto again = f.Ask(ScheduleShutdown{ 60 });
		REQUIRE(again);
		CHECK(again->isDone == 0);
		CHECK(again->shutdown == ShutdownState::ShuttingDown);
		const auto cancelled = f.Ask(CancelRealmShutdown{});
		REQUIRE(cancelled);
		CHECK(cancelled->isDone == 0);
		CHECK(cancelled->shutdown == ShutdownState::ShuttingDown);
		f.service->StopNow();
		f.AdvanceSeconds(120);
		CHECK(f.TakeLog().empty());
		CHECK(f.State().shutdown == ShutdownState::ShuttingDown);
	}

	SECTION("Another order replaces it")
	{
		const auto replaced = f.Ask(ScheduleShutdown{ 40 });
		REQUIRE(replaced);
		CHECK(replaced->isDone == 1);
		CHECK(replaced->shutdown == ShutdownState::Pending);
		f.AdvanceSeconds(16);
		CHECK(f.TakeLog() == Lines{ "shutdown in 40", "shutdown in 30" });
	}

	SECTION("Cancelled")
	{
		const auto cancelled = f.Ask(CancelRealmShutdown{});
		REQUIRE(cancelled);
		CHECK(cancelled->isDone == 1);
		CHECK(f.State().shutdown == ShutdownState::None);
		f.AdvanceSeconds(60);
		CHECK(f.TakeLog() == Lines{ "cancelled" });

		const auto none = f.Ask(CancelRealmShutdown{});
		REQUIRE(none);
		CHECK(none->isDone == 0);
		CHECK(none->shutdown == ShutdownState::None);
	}

	SECTION("The process has to end now")
	{
		f.service->StopNow();
		f.service->StopNow();
		f.AdvanceSeconds(60);
		CHECK(f.TakeLog() == Lines{ "stopping", "stop sessions", "nodes: stop", "nodes stopped" });
	}
}

TEST_CASE("Who orders an immediate shutdown hears of it before anything stops", "[operations_service]")
{
	OperationsFixture f;

	// The timers and the messages of the realm run in the same loop, in the order they were queued.
	f.service = nullptr;
	MessageBus bus{ [&f](std::function<void()> work) { f.queue.push_back(std::move(work)); }, [&f]() { return f.now; }, true };
	OperationsService service{ bus, f.asyncDatabase, f, "Haven", *f.records, [&f]() { return f.now; }, [&f](std::function<void()> work, GameTime) { f.queue.push_back(std::move(work)); } };
	service.Open();
	service.stopping.connect([&f]() { f.log.emplace_back("stopping"); });
	bus.Request<ScheduleShutdown>(Caller, Operations, { 0 }, [&f](const std::optional<ShutdownOrdered>& answer)
	{
		f.log.emplace_back(answer && answer->isDone ? "ordered" : "refused");
	});
	f.Deliver();
	CHECK(f.TakeLog() == Lines{ "ordered", "stopping", "nodes: stop" });
}

TEST_CASE("A shutdown too far away is refused", "[operations_service]")
{
	OperationsFixture f;
	const auto refused = f.Ask(ScheduleShutdown{ MaxShutdownDelaySeconds + 1 });
	REQUIRE(refused);
	CHECK(refused->isDone == 0);
	CHECK(refused->shutdown == ShutdownState::None);
	CHECK(f.TakeLog().empty());
}

TEST_CASE("Switching a feature reaches whoever owns it", "[operations_service]")
{
	OperationsFixture f;
	CHECK(f.Ask(SwitchSubsystem{ game::subsystem::Pets, 0 })->isKnown == 1);
	CHECK(f.TakeLog() == Lines{ "nodes: " + PetsId + " off" });

	CHECK(f.Ask(SwitchSubsystem{ game::subsystem::Guild, 0 })->isKnown == 1);
	CHECK(f.TakeLog() == Lines{ "switched " + GuildId + " off" });
	CHECK(f.Ask(SwitchSubsystem{ game::subsystem::Guild, 0 })->isKnown == 1);
	CHECK(f.TakeLog().empty());

	CHECK(f.Ask(SwitchSubsystem{ game::subsystem::Count_, 0 })->isKnown == 0);
	CHECK(f.TakeLog().empty());

	const RealmStateKnown state = f.State();
	REQUIRE(state.switches.size() == 2);
	for (const SwitchedSubsystem& entry : state.switches)
	{
		CHECK((entry.id == game::subsystem::Pets || entry.id == game::subsystem::Guild));
		CHECK(entry.isEnabled == 0);
	}
}

TEST_CASE("A node that joins learns the time and what was switched", "[operations_service]")
{
	OperationsFixture f;
	f.service->OnNodeReady(3);
	CHECK(f.TakeLog() == Lines{ "node 3: time 12" });

	f.Ask(SwitchSubsystem{ game::subsystem::Pets, 0 });
	f.Ask(SwitchSubsystem{ game::subsystem::BugReport, 0 });
	f.Ask(SwitchSubsystem{ game::subsystem::BugReport, 1 });
	f.Ask(SwitchSubsystem{ game::subsystem::Guild, 0 });
	f.TakeLog();

	f.service->OnNodeReady(4);
	CHECK(f.TakeLog() == Lines{ "node 4: time 12", "node 4: " + std::to_string(game::subsystem::BugReport) + " on", "node 4: " + PetsId + " off" });
}

TEST_CASE("The nodes end when the players of every worker are logged out", "[operations_service]")
{
	OperationsFixture f;
	TestRoute toOther;
	f.bus.AddWorkerRoute(2, toOther);
	const auto answerOfOther = [&f, &toOther]()
	{
		REQUIRE(toOther.packets.size() == 1);
		const std::vector<char> packet = toOther.packets.front();
		io::MemorySource source{ packet.data(), packet.data() + packet.size() };
		io::Reader reader{ source };
		RemoteMessage request;
		REQUIRE(request.Read(reader));
		REQUIRE(request.id == MessageId::StopSessions);
		f.bus.Receive({ MessageKind::Answer, request.receiver, request.sender, request.id, request.request, {} });
		f.Deliver();
	};
	const auto runOutOfTime = [&f]()
	{
		f.now += DefaultRequestLimit;
		f.bus.Update();
		f.Deliver();
	};

	SECTION("Both answer")
	{
		f.service->StopNow();
		f.AdvanceSeconds(0);
		CHECK(f.TakeLog() == Lines{ "stopping", "stop sessions" });
		answerOfOther();
		CHECK(f.TakeLog() == Lines{ "nodes: stop", "nodes stopped" });
	}

	SECTION("One answers")
	{
		f.service->StopNow();
		f.AdvanceSeconds(0);
		runOutOfTime();
		CHECK(f.TakeLog() == Lines{ "stopping", "stop sessions", "nodes: stop", "nodes stopped" });
	}

	SECTION("Nobody answers")
	{
		f.workerAnswers = false;
		f.service->StopNow();
		f.AdvanceSeconds(0);
		runOutOfTime();
		CHECK(f.TakeLog() == Lines{ "stopping", "stop sessions", "nodes: stop", "nodes stopped" });
	}

	SECTION("One is lost meanwhile")
	{
		f.service->StopNow();
		f.AdvanceSeconds(0);
		f.bus.RemoveWorkerRoute(2);
		f.Deliver();
		CHECK(f.TakeLog() == Lines{ "stopping", "stop sessions", "nodes: stop", "nodes stopped" });
	}

	SECTION("There is no worker")
	{
		f.bus.RemoveWorkerRoute(2);
		f.bus.SetHub();
		f.service->StopNow();
		f.AdvanceSeconds(0);
		CHECK(f.TakeLog() == Lines{ "stopping", "nodes: stop", "nodes stopped" });
	}
}

TEST_CASE_METHOD(OperationsFixture, "Workers learn the name of the realm", "[operations]")
{
	CHECK(State().name == "Haven");
}

TEST_CASE("A shutdown goes on after another hub has taken over", "[operations_service]")
{
	OperationsFixture last;
	last.Ask(ScheduleShutdown{ 600 });
	OperationsFixture f(last.Crash(), 100);
	CHECK(f.State().shutdown == ShutdownState::Pending);
	CHECK(f.State().remainingSeconds == 500);
	CHECK(f.service->IsShutdownPending());
	f.service->Open();
	f.Deliver();
	CHECK(f.TakeLog().empty());

	f.AdvanceSeconds(199);
	CHECK(f.TakeLog().empty());
	f.AdvanceSeconds(1);
	CHECK(f.TakeLog() == Lines{ "shutdown in 300" });

	SECTION("and can still be cancelled")
	{
		CHECK(f.Ask(CancelRealmShutdown{}).value().isDone != 0);
		OperationsFixture next(f.Crash());
		CHECK(next.State().shutdown == ShutdownState::None);
	}
	SECTION("and leaves nothing behind once it is due")
	{
		f.AdvanceSeconds(300);
		f.hub.RunDatabase();
		CHECK(f.hub.database.state.members.empty());
		CHECK(f.hub.database.state.shutdownAt == 0);
	}
}

TEST_CASE("A shutdown that became due without a hub ends the realm once the services open", "[operations_service]")
{
	OperationsFixture last;
	last.Ask(ScheduleShutdown{ 60 });
	OperationsFixture f(last.Crash(), 90);
	f.AdvanceSeconds(20);
	CHECK(f.TakeLog().empty());

	f.service->Open();
	f.AdvanceSeconds(0);
	CHECK(f.TakeLog() == Lines{ "stopping", "stop sessions", "nodes: stop", "nodes stopped" });
}

TEST_CASE("Time and switches are the same after another hub has taken over", "[operations_service]")
{
	OperationsFixture last;
	last.Ask(ChangeTimeOfDay{ 0, 20 * constants::OneHour, 0 });
	last.Ask(SwitchSubsystem{ game::subsystem::Pets, 1 });
	last.Ask(SwitchSubsystem{ game::subsystem::Pets, 0 });
	last.Ask(SwitchSubsystem{ game::subsystem::Guild, 0 });

	OperationsFixture f(last.Crash());
	const RealmStateKnown state = f.State();
	CHECK(state.isTimeOverridden != 0);
	CHECK(state.timeOfDay == 20 * constants::OneHour);
	CHECK(state.switches.size() == 2);
	CHECK(f.TakeLog().empty());

	f.service->OnNodeReady(3);
	CHECK(f.TakeLog() == Lines{ "node 3: time 20", "node 3: " + PetsId + " off" });

	SECTION("and the system time comes back for good")
	{
		f.Ask(ChangeTimeOfDay{ 1 });
		OperationsFixture next(f.Crash());
		CHECK(next.State().isTimeOverridden == 0);
	}
}

TEST_CASE("A realm that starts afresh is not told anything", "[operations_service]")
{
	OperationsFixture last;
	last.Ask(ScheduleShutdown{ 600 });
	last.Ask(ChangeTimeOfDay{ 0, 20 * constants::OneHour, 0 });
	last.Ask(SwitchSubsystem{ game::subsystem::Pets, 0 });
	last.hub.RunDatabase();
	const HubStateData state = last.hub.database.state;
	CHECK(state.shutdownAt == 5600);
	CHECK(state.isTimeChanged);
	CHECK(state.switches.size() == 1);

	OperationsFixture f(state);
	CHECK(f.State().shutdown == ShutdownState::None);
	CHECK(f.State().isTimeOverridden == 0);
	CHECK(f.State().switches.empty());
}
