// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// The real services on a hub and what two workers know of them. Between different processes there is no common order: a
// message from one worker to the other may come before or after the news of the hub on the same matter.

#include "catch.hpp"
#include "linked_bus_fixture.h"
#include "pending_writes.h"
#include "session_numbers.h"

#include "realm_server/services/channels/channel_service.h"
#include "realm_server/services/directory/directory_service.h"
#include "realm_server/services/groups/group_service.h"
#include "game/chat_channel_flags.h"
#include "realm_server/sessions/channel_sessions.h"
#include "realm_server/sessions/character_claims.h"
#include "realm_server/sessions/follow_links.h"
#include "realm_server/sessions/group_sessions.h"
#include "realm_server/sessions/guild_sessions.h"
#include "realm_server/sessions/session_presence.h"
#include "realm_server/sessions/whisper.h"

#include <map>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint64 Party = 7;
	constexpr uint64 Anna = 1;
	constexpr uint64 Bert = 2;
	constexpr uint64 Carl = 3;
	constexpr uint32 General = 1;

	const InstanceId Dungeon = InstanceId::from_string("00000000-0000-0000-0000-000000000001").value();

	using Lines = std::vector<std::string>;

	String GetName(const uint64 character)
	{
		const char* const names[] = { "Anna", "Bert", "Carl" };
		return names[character - 1];
	}

	/// Anna, Bert and Carl are a group.
	struct GroupDatabase final : IGroupDatabase
	{
		std::optional<std::vector<GroupData>> LoadGroups() override
		{
			GroupData data;
			data.id = Party;
			data.leaderGuid = Anna;
			for (const uint64 member : { Anna, Bert, Carl })
			{
				data.members.push_back({ member, GetName(member) });
			}
			return std::vector{ data };
		}

		void CreateGroup(uint64, uint64, uint8, uint8) override {}
		void SetGroupLootMethod(uint64, uint8, uint64, uint8) override {}
		void SetGroupLeader(uint64, uint64) override {}
		void AddGroupMember(uint64, uint64) override {}
		void RemoveGroupMember(uint64, uint64) override {}
		void DisbandGroup(uint64) override {}
	};

	struct ChannelDatabase final : IChatChannelDatabase
	{
		std::optional<std::vector<CharacterChannelState>> LoadCharacterChannelStates(uint64) override { return std::vector<CharacterChannelState>(); }
		void SetCharacterChannelState(uint64, uint32, uint8) override {}
		void SetCharacterGmFlags(uint64, uint8) override {}
	};

	/// What the sessions of a worker know, without the sessions.
	struct Worker
	{
		explicit Worker(MessageBusFixture& process, SessionNumbers& numbers)
			: bus(process.bus)
			, self(bus.GetWorker())
			, claims(bus, writes.GetAfterWrites(), numbers.GetStoreNode())
		{
			bus.Answer<DeliverWhisper>(self, [this](Endpoint, const DeliverWhisper& whisper, const std::function<void(WhisperDelivered)>& answer)
			{
				const bool isHere = sessions.contains(whisper.recipient);
				if (isHere)
				{
					shown.push_back(GetName(whisper.sender) + " whispers " + whisper.text);
				}
				answer({ isHere });
			});
			bus.Handle<GroupRoster>(self, [this](Endpoint, const GroupRoster& roster) { groups.SetRoster(roster); });
			bus.Handle<GroupMemberStats>(self, [this](const Endpoint sender, const GroupMemberStats& stats)
			{
				for (const uint64 recipient : stats.recipients)
				{
					if (groups.IsOnline(recipient, stats.character, sender.GetWorker()))
					{
						shown.push_back(GetName(recipient) + " sees " + GetName(stats.character) + " with " + std::to_string(stats.health));
					}
				}
			});
			bus.Handle<ChannelsEntered>(self, [this](Endpoint, const ChannelsEntered& message) { channels.Enter(message.character, message.channels); });
			bus.Handle<ChannelTexts>(self, [this](Endpoint, const ChannelTexts& message)
			{
				for (const ChannelText& text : message.texts)
				{
					shown.push_back(std::to_string(channels.GetMembers(message.channel, message.room).size()) + " read " + text.text);
				}
			});
		}

		/// As a session does it.
		void LogIn(LinkedBusFixture& f, const uint64 character)
		{
			claims.Claim(character, [this, character](const std::optional<uint64> claim)
			{
				if (!claim)
				{
					shown.push_back(GetName(character) + " is refused");
					return;
				}

				const uint64 session = *claim;
				groups.Begin(session, character);
				bus.Request(self, Endpoint::Service(ServiceId::Groups), OpenGroup{ character, session }, [this, character, session](const std::optional<GroupRoster>& roster)
				{
					REQUIRE(roster);
					groups.SetRoster(*roster);
					sessions[character] = session;
					presence.SetCharacter(session, character, { GetName(character), 1, 1, 1 });
					presence.ReachWorld(session);
					channels.Begin(character, session);
					bus.Send(self, Endpoint::Service(ServiceId::Channels), EnterChannels{ character, session, Party, 0 });
				});
			});
			f.DeliverAll();
		}

		void LogOut(const uint64 character)
		{
			const uint64 session = sessions.at(character);
			sessions.erase(character);
			groups.Remove(session);
			channels.Remove(character, session);
			presence.ClearCharacter(session);
			claims.EndUse(character, session);
		}

		void ReportHealth(const uint64 character, const uint16 health)
		{
			for (const auto& [worker, recipients] : groups.GetOnline(character, { character }))
			{
				GroupMemberStats stats;
				stats.character = character;
				stats.health = health;
				stats.recipients = recipients;
				bus.Send(self, Endpoint::Worker(worker), stats);
			}
		}

		MessageBus& bus;
		Endpoint self;
		PendingWrites writes;
		SessionPresence presence{ bus, self.GetWorker() };
		CharacterClaims claims;
		GroupSessions groups;
		ChannelSessions channels;

		/// By character.
		std::map<uint64, uint64> sessions;

		/// What players of this worker would see.
		Lines shown;
	};

	struct TwoWorkersFixture : LinkedBusFixture
	{
		GroupDatabase groupDatabase;
		ChannelDatabase channelDatabase;
		AsyncGroupDatabase asyncGroupDatabase{ [this](uint64, const std::function<void(IGroupDatabase&)>& work) { work(groupDatabase); },
			[this](std::function<void()> result) { hub.queue.push_back(std::move(result)); } };
		AsyncChatChannelDatabase asyncChannelDatabase{ [this](uint64, const std::function<void(IChatChannelDatabase&)>& work) { work(channelDatabase); },
			[this](std::function<void()> result) { hub.queue.push_back(std::move(result)); } };
		SessionNumbers numbers;
		DirectoryService directory{ hub.bus, numbers.GetRaise() };
		GroupService groups{ hub.bus, asyncGroupDatabase };
		ChannelService channels{ hub.bus, asyncChannelDatabase, { { General, "General", chat_channel_flags::JoinByDefault } }, 0 };
		Worker a{ first, numbers };
		Worker b{ second, numbers };

		TwoWorkersFixture()
		{
			groups.Load();
			DeliverAll();
			a.LogIn(*this, Anna);
			b.LogIn(*this, Bert);
			REQUIRE(a.shown.empty());
			REQUIRE(b.shown.empty());
		}

		/// Everything but the direct way from the second to the first worker.
		void DeliverHubFirst()
		{
			const std::deque<std::vector<char>> late = std::exchange(secondToFirst.packets, {});
			DeliverAll();
			secondToFirst.packets = late;
		}
	};
}

TEST_CASE_METHOD(TwoWorkersFixture, "A whisper reaches a character on the other worker", "[two_workers]")
{
	std::vector<WhisperResult> results;
	const auto whisper = [this, &results]() { SendWhisper(first.bus, a.self, Anna, "Bert", "hi", [&results](const WhisperResult result) { results.push_back(result); }); };
	whisper();
	DeliverAll();
	CHECK(b.shown == Lines{ "Anna whispers hi" });
	CHECK(results == std::vector{ WhisperResult::Sent });

	// Bert leaves while the next one is on its way.
	b.shown.clear();
	whisper();
	first.Deliver();
	firstToHub.DeliverTo(hub.bus);
	hub.Deliver();
	b.LogOut(Bert);
	DeliverAll();
	CHECK(b.shown.empty());

	whisper();
	DeliverAll();
	CHECK(results == std::vector{ WhisperResult::Sent, WhisperResult::NotOnline, WhisperResult::NotOnline });
}

TEST_CASE_METHOD(TwoWorkersFixture, "A whisper that is lost between the workers is not reported as sent", "[two_workers]")
{
	std::vector<WhisperResult> results;
	SendWhisper(first.bus, a.self, Anna, "Bert", "hi", [&results](const WhisperResult result) { results.push_back(result); });

	SECTION("There is no link")
	{
		first.bus.RemoveWorkerRoute(Second);
		DeliverAll();
	}
	SECTION("The link breaks while it is on its way")
	{
		first.Deliver();
		firstToHub.DeliverTo(hub.bus);
		hub.Deliver();
		hubToFirst.DeliverTo(first.bus);
		first.Deliver();
		REQUIRE(firstToSecond.packets.size() == 1);
		firstToSecond.packets.clear();
		first.now += DefaultRequestLimit;
		first.bus.Update();
		DeliverAll();
	}
	CHECK(results == std::vector{ WhisperResult::Unavailable });
	CHECK(b.shown.empty());
}

TEST_CASE_METHOD(TwoWorkersFixture, "The health of a group member crosses the workers", "[two_workers]")
{
	b.ReportHealth(Bert, 50);
	DeliverAll();
	CHECK(a.shown == Lines{ "Anna sees Bert with 50" });
	CHECK(b.shown.empty());
	a.shown.clear();

	SECTION("Too late: the member is offline")
	{
		b.ReportHealth(Bert, 40);
		b.LogOut(Bert);
		b.writes.Write();
		second.Deliver();
		DeliverHubFirst();
		REQUIRE(a.groups.GetRoster(Anna)->members[1].isOnline == 0);
		DeliverAll();
		CHECK(a.shown.empty());
	}

	SECTION("Too late: the member left the group")
	{
		b.ReportHealth(Bert, 40);
		second.bus.Send(b.self, Endpoint::Service(ServiceId::Groups), LeaveGroup{ Bert });
		second.Deliver();
		DeliverHubFirst();
		DeliverAll();
		CHECK(a.shown.empty());
	}

	SECTION("Too late: the member plays here now")
	{
		b.ReportHealth(Bert, 40);
		b.LogOut(Bert);
		b.writes.Write();
		second.Deliver();
		const std::deque<std::vector<char>> late = std::exchange(secondToFirst.packets, {});
		a.LogIn(*this, Bert);
		REQUIRE(a.sessions.contains(Bert));
		a.ReportHealth(Bert, 90);
		DeliverAll();
		secondToFirst.packets = late;
		DeliverAll();
		CHECK(a.shown == Lines{ "Anna sees Bert with 90" });
	}

	SECTION("Too early: the first worker does not know yet that the member is online")
	{
		// Carl logs in on the second worker, but the news of the hub do not reach the first one.
		const uint64 claim = 99;
		b.groups.Begin(claim, Carl);
		second.bus.Request(b.self, Endpoint::Service(ServiceId::Groups), OpenGroup{ Carl, claim }, [this](const std::optional<GroupRoster>& roster)
		{
			REQUIRE(roster);
			b.groups.SetRoster(*roster);
		});
		DeliverAll();
		b.presence.SetCharacter(claim, Carl, { GetName(Carl), 1, 1, 1 });
		b.presence.ReachWorld(claim);
		second.Deliver();
		secondToHub.DeliverTo(hub.bus);
		hub.Deliver();
		hubToSecond.DeliverTo(second.bus);
		second.Deliver();
		b.ReportHealth(Carl, 70);
		second.Deliver();
		REQUIRE_FALSE(secondToFirst.packets.empty());
		secondToFirst.DeliverTo(first.bus);
		first.Deliver();
		CHECK(a.shown.empty());

		// The next report counts.
		DeliverAll();
		b.ReportHealth(Carl, 60);
		DeliverAll();
		CHECK(a.shown == Lines{ "Anna sees Carl with 60" });
	}
}

TEST_CASE_METHOD(TwoWorkersFixture, "A channel room reaches over both workers", "[two_workers]")
{
	a.LogIn(*this, Carl);
	first.bus.Send(a.self, Endpoint::Service(ServiceId::Channels), SayInChannel{ Anna, General, "hello" });
	DeliverAll();
	channels.Flush();
	DeliverAll();
	CHECK(a.shown == Lines{ "2 read hello" });
	CHECK(b.shown == Lines{ "1 read hello" });
}

TEST_CASE_METHOD(TwoWorkersFixture, "A character changes to the other worker", "[two_workers]")
{
	const auto getWorker = [this]()
	{
		WorkerId worker = 0;
		first.bus.Request(a.self, Endpoint::Service(ServiceId::Directory), FindCharacter{ "Bert" }, [&worker](const std::optional<CharacterFound>& found)
		{
			REQUIRE(found);
			worker = found->isOnline ? found->worker : 0;
		});
		DeliverAll();
		return worker;
	};
	CHECK(getWorker() == Second);

	a.LogIn(*this, Bert);
	CHECK_FALSE(a.sessions.contains(Bert));
	b.LogOut(Bert);
	DeliverAll();
	CHECK_FALSE(a.sessions.contains(Bert));
	CHECK(getWorker() == 0);

	// Not before the data is written.
	b.writes.Write();
	DeliverAll();
	REQUIRE(a.sessions.contains(Bert));
	CHECK(getWorker() == First);
	REQUIRE(a.groups.GetRoster(Anna));
	CHECK(a.groups.GetRoster(Anna)->members[1].worker == First);

	// Old news of the second worker, under the number its session had there.
	b.presence.SetCharacter(1, Bert, { "Bert", 1, 1, 1 });
	b.presence.ClearCharacter(1);
	second.bus.Send(b.self, Endpoint::Service(ServiceId::Directory), ReleaseCharacter{ Bert, 1 });
	second.bus.Send(b.self, Endpoint::Service(ServiceId::Groups), CloseGroup{ Bert, 1 });
	DeliverAll();
	CHECK(getWorker() == First);
	CHECK(a.groups.GetRoster(Anna)->members[1].isOnline == 1);
	b.LogIn(*this, Bert);
	CHECK_FALSE(b.sessions.contains(Bert));
}

TEST_CASE("Guild positions of both workers are gathered", "[two_workers]")
{
	LinkedBusFixture f;
	std::vector<std::function<void(GuildPositions)>> pending;
	f.first.bus.Answer<FindGuildPositions>(Endpoint::Worker(1), [](Endpoint, const FindGuildPositions&, const std::function<void(GuildPositions)>& answer)
	{
		answer({ { { Anna, "Anna", 1.0f, 2.0f } } });
	});
	f.second.bus.Answer<FindGuildPositions>(Endpoint::Worker(2), [&pending](Endpoint, const FindGuildPositions&, const std::function<void(GuildPositions)>& answer) { pending.push_back(answer); });

	std::vector<size_t> results;
	GatherGuildPositions(f.first.bus, Endpoint::Worker(1), { 1, 2 }, { 5, 0, Dungeon }, [&results](const std::vector<GuildPosition>& positions) { results.push_back(positions.size()); });
	f.DeliverAll();
	REQUIRE(pending.size() == 1);
	CHECK(results.empty());

	SECTION("Both answer")
	{
		pending.front()({ { { Bert, "Bert", 3.0f, 4.0f } } });
		f.DeliverAll();
		CHECK(results == std::vector<size_t>{ 2 });
	}
	SECTION("The other one hangs")
	{
		f.first.now += DefaultRequestLimit;
		f.first.bus.Update();
		f.DeliverAll();
		CHECK(results == std::vector<size_t>{ 1 });
	}
	SECTION("The link breaks")
	{
		f.first.bus.RemoveWorkerRoute(2);
		f.DeliverAll();
		CHECK(results == std::vector<size_t>{ 1 });

		// Without a link nobody is waited for.
		GatherGuildPositions(f.first.bus, Endpoint::Worker(1), { 1, 2 }, { 5, 0, Dungeon }, [&results](const std::vector<GuildPosition>& positions) { results.push_back(positions.size()); });
		f.DeliverAll();
		CHECK(results == std::vector<size_t>{ 1, 1 });
	}
}
