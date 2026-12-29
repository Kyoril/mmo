// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_load/hub_worker.h"
#include "realm_load/load_identity.h"

#include "nodes/node_messages.h"
#include "services/channels/channel_messages.h"
#include "services/directory/directory_messages.h"
#include "services/friends/friend_messages.h"
#include "services/gate/gate_messages.h"
#include "services/groups/group_messages.h"
#include "services/operations/operations_messages.h"
#include "services/placement/placement_messages.h"

#include <algorithm>
#include <deque>

using namespace mmo;

namespace
{
	constexpr uint32 Client = 7;
	constexpr uint64 FirstCharacter = 100;
	constexpr uint64 Character = FirstCharacter + Client;
	constexpr uint64 Party = 55;
	constexpr uint32 Forest = 0;
	constexpr uint32 Desert = 9001;
	constexpr NodeId Node = 3;

	InstanceId MakeShard(const uint8 number)
	{
		std::array<uint8, 16> bytes{};
		bytes[15] = number;
		return InstanceId(bytes);
	}

	const InstanceId Home = MakeShard(1);
	const InstanceId Other = MakeShard(2);

	/// Services that note what they get and answer everything with yes.
	struct HubWorkerFixture
	{
		std::deque<std::function<void()>> queue;
		GameTime now = 1000;
		MessageBus bus{ [this](std::function<void()> work) { queue.push_back(std::move(work)); }, [this]() { return now; }, true };
		LoadReport report;
		HubWorker worker{ bus, report, FirstCharacter, 0 };

		/// The messages in the order in which they came.
		std::vector<MessageId> received;
		std::vector<uint32> entered;
		std::vector<uint32> changed;
		std::vector<String> failures;
		std::vector<InstanceId> instances;

		std::optional<MessageId> silent;
		VerifyResult verifyResult = VerifyResult::Verified;
		uint8 isHeld = 1;
		std::vector<OpenSession> opened;
		std::vector<CloseSession> closed;
		std::vector<ClaimCharacter> claimed;
		std::vector<ReleaseCharacter> released;
		std::vector<PlaceCharacter> placed;
		std::vector<LeavePlacement> left;
		std::vector<CharacterEntered> characters;
		std::vector<EnterChannels> channels;
		std::vector<SayInChannel> texts;
		std::vector<TakeReservedPlace> taken;
		std::vector<PlaceReturned> places;

		template<class T>
		void Take(const ServiceId service, std::vector<T>* list = nullptr)
		{
			bus.Handle<T>(Endpoint::Service(service), [this, list](Endpoint, const T& message)
			{
				received.push_back(T::Id);
				if (list)
				{
					list->push_back(message);
				}
			});
		}

		template<class T, class F>
		void Reply(const ServiceId service, F makeAnswer)
		{
			bus.Answer<T>(Endpoint::Service(service), [this, makeAnswer](Endpoint, const T& request, const std::function<void(typename T::Answer)>& answer)
			{
				received.push_back(T::Id);
				if (silent != T::Id)
				{
					answer(makeAnswer(request));
				}
			});
		}

		HubWorkerFixture()
		{
			Reply<VerifySession>(ServiceId::Gate, [this](const VerifySession&) { return SessionVerified{ verifyResult, 40, 0, {}, {}, 9 }; });
			Reply<OpenSession>(ServiceId::Directory, [this](const OpenSession& request) { opened.push_back(request); return SessionOpened{ true }; });
			Reply<ClaimCharacter>(ServiceId::Directory, [this](const ClaimCharacter& request) { claimed.push_back(request); return CharacterClaimed{ true, 5 }; });
			Reply<OpenFriendList>(ServiceId::Friends, [](const OpenFriendList&) { return FriendListOpened{}; });
			Reply<OpenGroup>(ServiceId::Groups, [](const OpenGroup&) { GroupRoster roster; roster.group = Party; return roster; });
			Reply<HoldPlace>(ServiceId::Placement, [this](const HoldPlace&) { return PlaceHeld{ isHeld }; });
			Reply<FindCharacter>(ServiceId::Directory, [](const FindCharacter&) { return CharacterFound{ true, 1, 1 }; });
			Reply<PlaceCharacter>(ServiceId::Placement, [this](const PlaceCharacter& request)
			{
				placed.push_back(request);
				CharacterPlaced answer;
				answer.result = PlacementResult::Placed;
				answer.node = Node;
				answer.instance = Home;
				return answer;
			});
			bus.Answer<AskRealmState>(Endpoint::Service(ServiceId::Operations), [](Endpoint, const AskRealmState&, const std::function<void(RealmStateKnown)>& answer) { answer({}); });
			Take<CharacterEntered>(ServiceId::Directory, &characters);
			Take<CharacterReachedWorld>(ServiceId::Directory);
			Take<CharacterLeft>(ServiceId::Directory);
			Take<CloseSession>(ServiceId::Directory, &closed);
			Take<ReleaseCharacter>(ServiceId::Directory, &released);
			Take<SessionsReturned>(ServiceId::Directory);
			Take<CharactersReturned>(ServiceId::Directory);
			Take<ClaimsReturned>(ServiceId::Directory);
			Take<CloseFriendList>(ServiceId::Friends);
			Take<CloseGroup>(ServiceId::Groups);
			Take<GroupReturned>(ServiceId::Groups);
			Take<CharacterArrived>(ServiceId::Placement);
			Take<LeavePlacement>(ServiceId::Placement, &left);
			Take<TakeReservedPlace>(ServiceId::Placement, &taken);
			Take<PlaceReturned>(ServiceId::Placement, &places);
			Take<WorkerNodes>(ServiceId::Placement);
			Take<EnterChannels>(ServiceId::Channels, &channels);
			Take<SayInChannel>(ServiceId::Channels, &texts);
			Take<WorkerLoad>(ServiceId::Gate);
			Take<WorkerReported>(ServiceId::Gate);

			worker.entered.connect([this](const uint32 client) { entered.push_back(client); });
			worker.mapChanged.connect([this](const uint32 client) { changed.push_back(client); });
			worker.failed.connect([this](uint32, const String& reason) { failures.push_back(reason); });
			worker.instanceChanged.connect([this](const NodeId, const InstanceId& from, const NodeId, const InstanceId& to) { instances = { from, to }; });
		}

		void Deliver()
		{
			while (!queue.empty())
			{
				const std::function<void()> work = std::move(queue.front());
				queue.pop_front();
				work();
			}
		}

		void Login()
		{
			worker.Login(Client, Forest);
			Deliver();
		}

		template<class T>
		void Tell(T message)
		{
			bus.Send(Endpoint::Service(ServiceId::Placement), bus.GetWorker(), std::move(message));
			Deliver();
		}

		[[nodiscard]] size_t GetAnswers(const HubRequest request) const { return report.requests[static_cast<size_t>(request)].GetCount(); }
	};
}

TEST_CASE_METHOD(HubWorkerFixture, "A login asks in the order of a worker", "[hub_worker]")
{
	Login();

	// Player::OnAuthSession, ClaimCharacter, the modules in OnCharacterLoading, OnCharacterData, EnterMap and OnWorldJoined.
	CHECK(received == std::vector{ MessageId::VerifySession, MessageId::OpenSession, MessageId::ClaimCharacter, MessageId::OpenFriendList, MessageId::OpenGroup,
		MessageId::CharacterEntered, MessageId::PlaceCharacter, MessageId::CharacterReachedWorld, MessageId::EnterChannels, MessageId::CharacterArrived });
	CHECK(entered == std::vector<uint32>{ Client });
	CHECK(failures.empty());
	CHECK(worker.IsInWorld(Client));
	CHECK(worker.GetGroup(Client) == Party);
	CHECK(worker.GetOpenRequests() == 0);

	REQUIRE(opened.size() == 1);
	CHECK(opened[0].account == 40);
	CHECK(opened[0].verification == 9);
	REQUIRE(claimed.size() == 1);
	CHECK(claimed[0].character == Character);
	REQUIRE(characters.size() == 1);
	CHECK(characters[0].character == Character);
	CHECK(characters[0].profile.name == load_identity::GetCharacterName(Client));
	REQUIRE(placed.size() == 1);
	CHECK(placed[0].map == Forest);
	CHECK(placed[0].isLogin == 1);
	REQUIRE(channels.size() == 1);
	CHECK(channels[0].group == Party);
	CHECK(instances == std::vector{ InstanceId(), Home });

	for (const HubRequest request : { HubRequest::Verify, HubRequest::OpenSession, HubRequest::Claim, HubRequest::OpenFriends, HubRequest::OpenGroup, HubRequest::Place })
	{
		CHECK(GetAnswers(request) == 1);
	}
}

TEST_CASE_METHOD(HubWorkerFixture, "A logout gives everything back", "[hub_worker]")
{
	Login();
	received.clear();
	worker.Logout(Client);
	Deliver();

	REQUIRE(received == std::vector{ MessageId::LeavePlacement, MessageId::CharacterLeft, MessageId::CloseSession, MessageId::ReleaseCharacter });
	CHECK(left[0].session == placed[0].session);
	CHECK(closed[0].connection == opened[0].connection);
	CHECK(released[0].claim == claimed[0].claim);
	CHECK(instances == std::vector{ Home, InstanceId() });
	CHECK_FALSE(worker.IsInWorld(Client));

	Login();
	CHECK(entered.size() == 2);
	CHECK(opened[1].connection != opened[0].connection);
	CHECK(claimed[1].claim != claimed[0].claim);
	CHECK(placed[1].session != placed[0].session);
}

TEST_CASE_METHOD(HubWorkerFixture, "A refused step ends the login and closes the session", "[hub_worker]")
{
	SECTION("the login server does not know the account")
	{
		verifyResult = VerifyResult::Refused;
		Login();
		CHECK(received == std::vector{ MessageId::VerifySession });
	}
	SECTION("the group service does not answer")
	{
		silent = MessageId::OpenGroup;
		Login();
		CHECK(worker.GetOpenRequests() == 1);
		now += constants::OneMinute;
		bus.Update();
		Deliver();
		CHECK(received == std::vector{ MessageId::VerifySession, MessageId::OpenSession, MessageId::ClaimCharacter, MessageId::OpenFriendList, MessageId::OpenGroup,
			MessageId::CloseFriendList, MessageId::CloseGroup, MessageId::CloseSession, MessageId::ReleaseCharacter });
		CHECK(report.unansweredRequests == 1);
	}
	CHECK(failures.size() == 1);
	CHECK(entered.empty());
	CHECK(worker.GetOpenRequests() == 0);
}

TEST_CASE_METHOD(HubWorkerFixture, "An answer after the logout changes nothing", "[hub_worker]")
{
	worker.Login(Client, Forest);
	worker.Logout(Client);
	Deliver();
	CHECK(entered.empty());
	CHECK(failures.empty());
	CHECK(received == std::vector{ MessageId::VerifySession });
}

TEST_CASE_METHOD(HubWorkerFixture, "A character changes the map with a new session of placement", "[hub_worker]")
{
	Login();
	received.clear();
	worker.ChangeMap(Client, Desert);

	SECTION("with a place")
	{
		Deliver();
		REQUIRE(received == std::vector{ MessageId::HoldPlace, MessageId::PlaceCharacter, MessageId::CharacterArrived });
		CHECK(placed[1].map == Desert);
		CHECK(placed[1].isLogin == 0);
		CHECK(placed[1].session != placed[0].session);
		CHECK(worker.GetMap(Client) == Desert);
		CHECK(changed == std::vector<uint32>{ Client });
		CHECK(entered.size() == 1);
	}
	SECTION("without one it stays")
	{
		isHeld = 0;
		Deliver();
		CHECK(received == std::vector{ MessageId::HoldPlace });
		CHECK(worker.GetMap(Client) == Forest);
		CHECK(worker.IsInWorld(Client));
		CHECK(report.failures.size() == 1);
	}
}

TEST_CASE_METHOD(HubWorkerFixture, "A character that is sent to its group goes there", "[hub_worker]")
{
	Login();
	received.clear();
	Tell(MoveCharacter{ Character, placed[0].session, 3, Other, Node, MoveKind::WhenFree });
	REQUIRE(received == std::vector{ MessageId::TakeReservedPlace, MessageId::CharacterArrived });
	REQUIRE(taken.size() == 1);
	CHECK(taken[0].instance == Other);
	CHECK(taken[0].session == placed[0].session);
	CHECK(instances == std::vector{ Home, Other });

	// An order for a session that is over.
	received.clear();
	Tell(MoveCharacter{ Character, placed[0].session + 1, 4, Home, Node, MoveKind::WhenFree });
	CHECK(received.empty());
}

TEST_CASE_METHOD(HubWorkerFixture, "Whispers ask for the recipient, and channels get texts", "[hub_worker]")
{
	Login();
	worker.Whisper(Client, "Somebody");
	Deliver();
	CHECK(GetAnswers(HubRequest::Find) == 1);

	CHECK_FALSE(worker.WriteToChannel(Client));
	bus.Send(Endpoint::Service(ServiceId::Channels), bus.GetWorker(), ChannelsEntered{ Character, opened[0].connection, { { 4, 2, 0, "General" } } });
	Deliver();
	CHECK_FALSE(worker.WriteToChannel(Client));

	bus.Send(Endpoint::Service(ServiceId::Channels), bus.GetWorker(), ChannelsEntered{ Character, channels[0].session, { { 4, 2, 0, "General" } } });
	Deliver();
	CHECK(worker.WriteToChannel(Client));
	Deliver();
	REQUIRE(texts.size() == 1);
	CHECK(texts[0].channel == 4);
}

TEST_CASE_METHOD(HubWorkerFixture, "A kicked session ends", "[hub_worker]")
{
	Login();
	bus.Send(Endpoint::Service(ServiceId::Directory), bus.GetWorker(), KickSession{ opened[0].connection });
	Deliver();
	CHECK(failures.size() == 1);
	CHECK_FALSE(worker.IsInWorld(Client));
	CHECK(closed.size() == 1);
}

TEST_CASE_METHOD(HubWorkerFixture, "A new hub is told everything", "[hub_worker]")
{
	Login();
	bus.Send(Endpoint::Service(ServiceId::Channels), bus.GetWorker(), ChannelsEntered{ Character, channels[0].session, { { 4, 2, 0, "General" } } });
	Deliver();
	received.clear();
	worker.Report();
	Deliver();

	// Worker::ReportToHub
	REQUIRE(received == std::vector{ MessageId::SessionsReturned, MessageId::CharactersReturned, MessageId::ClaimsReturned, MessageId::WorkerNodes, MessageId::GroupReturned,
		MessageId::EnterChannels, MessageId::PlaceReturned, MessageId::WorkerReported, MessageId::WorkerLoad });
	CHECK(channels[1].current.size() == 1);
	CHECK(places[0].instance == Home);
	CHECK(places[0].node == Node);
	CHECK(places[0].isInWorld == 1);
}

TEST_CASE_METHOD(HubWorkerFixture, "The load is reported when it has changed", "[hub_worker]")
{
	const auto count = [this]() { Deliver(); return std::ranges::count(received, MessageId::WorkerLoad); };
	worker.ReportLoad();
	CHECK(count() == 1);
	worker.ReportLoad();
	CHECK(count() == 1);
	Login();
	worker.ReportLoad();
	CHECK(count() == 2);
}
