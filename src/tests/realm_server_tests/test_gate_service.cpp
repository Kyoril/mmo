// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Clients come in through the gate. If it mixes up answers, somebody plays on a foreign account; if it miscounts, players are
// sent to a full worker.

#include "catch.hpp"
#include "linked_bus_fixture.h"
#include "session_numbers.h"

#include "realm_server/services/directory/directory_service.h"
#include "realm_server/services/gate/gate_service.h"
#include "realm_server/sessions/player_manager.h"
#include "realm_server/sessions/realm_state.h"

#include <string>
#include <vector>

using namespace mmo;

namespace
{
	constexpr Endpoint Gate = Endpoint::Service(ServiceId::Gate);

	/// Answers when the test wants it to.
	struct LoginServer final : ILoginServer
	{
		bool isConnected = true;
		std::vector<std::pair<VerifySession, Verified>> requests;

		bool Verify(const VerifySession& request, Verified verified) override
		{
			if (isConnected)
			{
				requests.emplace_back(request, std::move(verified));
			}
			return isConnected;
		}

		void Accept(const size_t index, const uint64 account)
		{
			BigNumber key;
			key.setHexStr("0123456789ABCDEF");
			requests[index].second(true, account, 3, key, { "beta", "early" });
		}
	};

	struct GateFixture : MessageBusFixture
	{
		LoginServer loginServer;
		GateService gate{ bus, loginServer };
		std::vector<std::optional<SessionVerified>> answers;

		void Verify(const String& account)
		{
			VerifySession request{ account, 11, 22 };
			request.clientHash.fill(0xAB);
			bus.Request(bus.GetWorker(), Gate, std::move(request), [this](const std::optional<SessionVerified>& answer) { answers.push_back(answer); }, VerifyLimit);
			Deliver();
		}
	};
}

TEST_CASE_METHOD(GateFixture, "A verified client gets its account, key and features", "[gate]")
{
	Verify("ANNA");
	Verify("BERT");
	REQUIRE(loginServer.requests.size() == 2);
	const VerifySession& asked = loginServer.requests[0].first;
	CHECK(asked.account == "ANNA");
	CHECK(asked.clientSeed == 11);
	CHECK(asked.serverSeed == 22);
	CHECK(asked.clientHash[0] == 0xAB);
	CHECK(asked.clientHash[19] == 0xAB);

	loginServer.Accept(1, 8);
	loginServer.Accept(0, 7);
	Deliver();
	REQUIRE(answers.size() == 2);
	REQUIRE(answers[1]);
	const SessionVerified& anna = *answers[1];
	CHECK(anna.result == VerifyResult::Verified);
	CHECK(anna.account == 7);
	CHECK(anna.gmLevel == 3);
	CHECK(anna.features == std::vector<String>{ "beta", "early" });
	BigNumber key;
	key.setBinary(anna.sessionKey);
	CHECK(key.asHexStr() == "0123456789ABCDEF");

	// In the order the login server answered.
	CHECK(answers[0]->account == 8);
	CHECK(answers[0]->verification == 1);
	CHECK(anna.verification == 2);
}

TEST_CASE_METHOD(GateFixture, "A client the login server refuses is refused", "[gate]")
{
	Verify("ANNA");
	loginServer.requests[0].second(false, 0, 0, {}, {});
	Deliver();
	REQUIRE(answers.size() == 1);
	CHECK(answers[0]->result == VerifyResult::Refused);
}

TEST_CASE_METHOD(GateFixture, "Without a login server the answer is unavailable", "[gate]")
{
	gate.OnLoggedIn();
	loginServer.isConnected = false;
	Verify("ANNA");
	REQUIRE(answers.size() == 1);
	CHECK(answers[0]->result == VerifyResult::Unavailable);
}

TEST_CASE_METHOD(GateFixture, "Clients that come before the first login at the login server wait for it", "[gate]")
{
	loginServer.isConnected = false;
	Verify("ANNA");
	now += VerifyLimit - 1;
	Verify("BERT");
	Verify("CARL");
	bus.Update();
	Deliver();
	CHECK(answers.empty());

	// Nobody waits for Anna any more.
	now += 1;
	bus.Update();
	Deliver();
	REQUIRE(answers.size() == 1);
	CHECK(!answers[0]);
	loginServer.isConnected = true;
	gate.OnLoggedIn();
	REQUIRE(loginServer.requests.size() == 2);
	CHECK(loginServer.requests[0].first.account == "BERT");
	CHECK(loginServer.requests[1].first.account == "CARL");
	loginServer.Accept(0, 8);
	Deliver();
	REQUIRE(answers.size() == 2);
	CHECK(answers[1]->account == 8);
	gate.OnLoggedIn();
	CHECK(loginServer.requests.size() == 2);
}

TEST_CASE_METHOD(GateFixture, "An answer after the limit reaches nobody", "[gate]")
{
	Verify("ANNA");
	now += VerifyLimit - 1;
	bus.Update();
	Deliver();
	CHECK(answers.empty());
	now += 1;
	bus.Update();
	Deliver();
	REQUIRE(answers.size() == 1);
	CHECK(!answers[0]);

	loginServer.Accept(0, 7);
	Deliver();
	CHECK(answers.size() == 1);
}

TEST_CASE_METHOD(GateFixture, "A kick names the last verification given out", "[gate]")
{
	std::vector<KickAccount> kicks;
	bus.Handle<KickAccount>(Endpoint::Service(ServiceId::Directory), [&kicks](Endpoint, const KickAccount& kick) { kicks.push_back(kick); });
	Verify("ANNA");
	Verify("ANNA");
	loginServer.Accept(0, 7);
	loginServer.Accept(1, 7);
	gate.OnAccountKicked(7, auth::session_kick_reason::AccountBanned);
	gate.OnAccountKicked(8, std::nullopt);
	Deliver();
	REQUIRE(kicks.size() == 2);
	CHECK(kicks[0].account == 7);
	CHECK(kicks[0].hasReason);
	CHECK(kicks[0].reason == auth::session_kick_reason::AccountBanned);
	CHECK(kicks[0].verifiedUpTo == 2);
	CHECK(kicks[1].account == 8);
	CHECK(!kicks[1].hasReason);
}

TEST_CASE_METHOD(LinkedBusFixture, "The players of all workers are counted, those of a removed one are not", "[gate]")
{
	LoginServer loginServer;
	GateService gate{ hub.bus, loginServer };
	gate.AddWorker(First, "ONE");
	gate.AddWorker(Second, "TWO");
	first.bus.Send(first.bus.GetWorker(), Gate, WorkerLoad{ 5, 100, "a.example", 8130 });
	second.bus.Send(second.bus.GetWorker(), Gate, WorkerLoad{ 7, 100, "b.example", 8130 });
	DeliverAll();
	CHECK(gate.GetPlayerCount() == 12);

	second.bus.Send(second.bus.GetWorker(), Gate, WorkerLoad{ 1, 100, "b.example", 8130 });
	DeliverAll();
	CHECK(gate.GetPlayerCount() == 6);

	gate.RemoveWorker(First);
	CHECK(gate.GetPlayerCount() == 1);

	// What a removed worker sent last does not bring it back.
	first.bus.Send(first.bus.GetWorker(), Gate, WorkerLoad{ 5, 100, "a.example", 8130 });
	DeliverAll();
	CHECK(gate.GetPlayerCount() == 1);
}

TEST_CASE_METHOD(LinkedBusFixture, "A kick reaches only the worker of the session", "[gate]")
{
	LoginServer loginServer;
	SessionNumbers numbers;
	DirectoryService directory{ hub.bus, numbers.GetRaise() };
	GateService gate{ hub.bus, loginServer };
	std::vector<std::string> kicked;
	uint64 account = 7;
	for (MessageBus* const bus : { &first.bus, &second.bus })
	{
		bus->Handle<KickSession>(bus->GetWorker(), [&kicked, bus](Endpoint, const KickSession& message)
		{
			kicked.push_back(std::to_string(bus->GetWorker().GetWorker()) + "/" + std::to_string(message.connection));
		});
		// Every worker counts its connections from 1.
		bus->Request(bus->GetWorker(), Endpoint::Service(ServiceId::Directory), OpenSession{ account++, 1, 1 }, [](const std::optional<SessionOpened>& answer) { CHECK(answer->isOpen); });
	}
	DeliverAll();

	gate.OnAccountKicked(8, std::nullopt);
	DeliverAll();
	CHECK(kicked == std::vector<std::string>{ "2/1" });
}

TEST_CASE_METHOD(LinkedBusFixture, "A worker is listed once it has told its address", "[gate]")
{
	using Workers = std::vector<auth::RealmWorker>;
	LoginServer loginServer;
	GateService gate{ hub.bus, loginServer };
	std::vector<Workers> reports;
	gate.workersChanged.connect([&reports](const Workers& workers) { reports.push_back(workers); });
	const auto wait = [&](const GameTime time)
	{
		DeliverAll();
		hub.now += time;
		gate.Update();
	};

	// A login server that is new learns that there is nobody yet.
	gate.AddWorker(First, "ONE");
	gate.AddWorker(Second, "TWO");
	wait(constants::OneMinute);
	CHECK(reports.empty());
	gate.ReportWorkers();
	CHECK(std::exchange(reports, {}) == std::vector<Workers>{ {} });

	second.bus.Send(second.bus.GetWorker(), Gate, WorkerLoad{ 7, 100, "b.example", 8131 });
	wait(constants::OneMinute);
	CHECK(std::exchange(reports, {}) == std::vector<Workers>{ { { "b.example", 8131, 7, 100 } } });

	// Once a second at most, and only when it changed.
	first.bus.Send(first.bus.GetWorker(), Gate, WorkerLoad{ 5, 200, "a.example", 8130 });
	wait(constants::OneSecond - 1);
	CHECK(reports.empty());
	wait(1);
	CHECK(std::exchange(reports, {}) == std::vector<Workers>{ { { "a.example", 8130, 5, 200 }, { "b.example", 8131, 7, 100 } } });
	wait(constants::OneMinute);
	CHECK(reports.empty());

	gate.RemoveWorker(First);
	wait(constants::OneSecond);
	CHECK(std::exchange(reports, {}) == std::vector<Workers>{ { { "b.example", 8131, 7, 100 } } });
	gate.ReportWorkers();
	CHECK(reports == std::vector<Workers>{ { { "b.example", 8131, 7, 100 } } });
}

TEST_CASE_METHOD(LinkedBusFixture, "The workers are listed with name, address and players", "[gate]")
{
	LoginServer loginServer;
	GateService gate{ hub.bus, loginServer };
	gate.AddWorker(Second, "TWO");
	gate.AddWorker(First, "ONE");
	second.bus.Send(second.bus.GetWorker(), Gate, WorkerLoad{ 7, 100, "b.example", 8131 });
	std::optional<WorkerList> list;
	DeliverAll();
	hub.bus.Request(Endpoint::Rest(), Gate, ListWorkers{}, [&list](const std::optional<WorkerList>& answer) { list = answer; });
	DeliverAll();
	REQUIRE(list);
	CHECK(list->workers == std::vector<WorkerList::Entry>{ { First, "ONE", {} }, { Second, "TWO", { 7, 100, "b.example", 8131 } } });

	// It survives the way between processes.
	first.bus.Request(first.bus.GetWorker(), Gate, ListWorkers{}, [&list](const std::optional<WorkerList>& answer) { list = answer; });
	list.reset();
	DeliverAll();
	REQUIRE(list);
	CHECK(list->workers.size() == 2);
	CHECK(list->workers[1].load.clientAddress == "b.example");
}

TEST_CASE_METHOD(GateFixture, "A worker that stops gets no more players", "[gate]")
{
	const RealmState realmState{ []() { return 0; }, []() { return 0; } };
	PlayerManager players{ 10, realmState, bus, [](uint64, const std::function<void()>& done) { done(); } };
	size_t known = 0;
	const scoped_connection connection{ gate.workersChanged.connect([&known](const std::vector<auth::RealmWorker>& workers) { known = workers.size(); }) };
	const auto report = [this]()
	{
		Deliver();
		gate.ReportWorkers();
	};
	gate.AddWorker(LocalWorker, "A");
	players.ReportLoad("a.example", 8130);
	report();
	REQUIRE(known == 1);

	// It has the most room of all once its players are gone.
	players.StopTakingPlayers();
	report();
	CHECK(known == 0);
	players.ReportLoad("a.example", 8130);
	report();
	CHECK(known == 0);
}

TEST_CASE_METHOD(LinkedBusFixture, "A worker that is drained or away gets no more players", "[gate]")
{
	using Names = std::vector<String>;
	LoginServer loginServer;
	bool isSecondConnected = true;
	GateService gate{ hub.bus, loginServer, [&isSecondConnected](const WorkerId worker) { return worker != Second || isSecondConnected; } };
	Names addresses;
	gate.workersChanged.connect([&addresses](const std::vector<auth::RealmWorker>& workers)
	{
		addresses.clear();
		for (const auth::RealmWorker& worker : workers)
		{
			addresses.push_back(worker.address);
		}
	});
	const auto getAddresses = [&]()
	{
		hub.now += constants::OneSecond;
		gate.Update();
		return addresses;
	};
	const auto order = [this](const auto& message)
	{
		uint8 result = 0xFF;
		hub.bus.Request(Endpoint::Rest(), Gate, message, [&result](const std::optional<WorkerOrderResult>& answer) { result = answer ? answer->result : 0xFF; });
		DeliverAll();
		return result;
	};
	const auto getStates = [this]()
	{
		std::vector<WorkerState> states;
		// From another process, so that the state survives the way.
		first.bus.Request(first.bus.GetWorker(), Gate, ListWorkers{}, [&states](const std::optional<WorkerList>& answer)
		{
			REQUIRE(answer);
			for (const WorkerList::Entry& entry : answer->workers)
			{
				states.push_back(entry.state);
			}
		});
		DeliverAll();
		return states;
	};
	gate.AddWorker(First, "ONE");
	gate.AddWorker(Second, "TWO");
	first.bus.Send(first.bus.GetWorker(), Gate, WorkerLoad{ 5, 100, "a.example", 8130 });
	second.bus.Send(second.bus.GetWorker(), Gate, WorkerLoad{ 7, 100, "b.example", 8130 });
	DeliverAll();
	REQUIRE(getAddresses() == Names{ "a.example", "b.example" });

	CHECK(order(DrainWorker{ First }) == WorkerOrderResult::Done);
	CHECK(getAddresses() == Names{ "b.example" });
	CHECK(getStates() == std::vector{ WorkerState::Draining, WorkerState::Active });
	CHECK(gate.GetPlayerCount() == 12);

	isSecondConnected = false;
	CHECK(getAddresses().empty());
	CHECK(getStates() == std::vector{ WorkerState::Draining, WorkerState::Away });
	CHECK(gate.GetPlayerCount() == 12);
	isSecondConnected = true;
	CHECK(getAddresses() == Names{ "b.example" });

	CHECK(order(KeepWorker{ First }) == WorkerOrderResult::Done);
	CHECK(getAddresses() == Names{ "a.example", "b.example" });
	CHECK(getStates() == std::vector{ WorkerState::Active, WorkerState::Active });

	CHECK(order(DrainWorker{ 77 }) == WorkerOrderResult::Unknown);
	CHECK(order(KeepWorker{ 77 }) == WorkerOrderResult::Unknown);

	// The process that takes the place of a drained one is a new worker.
	CHECK(order(DrainWorker{ First }) == WorkerOrderResult::Done);
	gate.RemoveWorker(First);
	gate.AddWorker(First, "ONE");
	first.bus.Send(first.bus.GetWorker(), Gate, WorkerLoad{ 0, 100, "a.example", 8130 });
	DeliverAll();
	CHECK(getAddresses() == Names{ "a.example", "b.example" });
}

TEST_CASE_METHOD(GateFixture, "The only process of a realm cannot be drained", "[gate]")
{
	gate.AddWorker(LocalWorker, "");
	uint8 result = 0xFF;
	bus.Request(Endpoint::Rest(), Gate, DrainWorker{ LocalWorker }, [&result](const std::optional<WorkerOrderResult>& answer) { result = answer ? answer->result : 0xFF; });
	Deliver();
	CHECK(result == WorkerOrderResult::OwnProcess);
}
