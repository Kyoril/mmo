// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "message_bus_fixture.h"
#include "session_numbers.h"

#include "realm_server/services/directory/directory_service.h"
#include "realm_server/services/guilds/guild_service.h"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	constexpr WorkerId OtherWorker = 2;
	constexpr uint64 Owls = 7;

	// The leader and an initiate play on this worker, the officer on the other one.
	constexpr uint64 Lea = 1;
	constexpr uint64 Otto = 2;
	constexpr uint64 Ina = 3;
	constexpr uint64 Sven = 9;

	using Lines = std::vector<std::string>;

	std::string Join(const std::vector<uint64>& ids)
	{
		std::string text;
		for (const uint64 id : ids)
		{
			text += " " + std::to_string(id);
		}
		return text;
	}

	/// Records what is written.
	struct MemoryGuildDatabase final : IGuildDatabase
	{
		std::optional<std::vector<GuildData>> guilds{ std::vector<GuildData>{ { Owls, "Owls", Lea, "Hello", GetDefaultGuildRanks(), {
			{ Ina, 4, "Ina", 1, 5, 6 },
			{ Otto, 1, "Otto", 9, 5, 6 },
			{ Lea, 0, "Lea", 10, 5, 6 } } } } };
		Lines writes;
		bool writeFails = false;

		void Write(const std::string& line)
		{
			if (writeFails)
			{
				throw std::runtime_error("write failed");
			}
			writes.push_back(line);
		}

		std::optional<std::vector<GuildData>> LoadGuilds() override { return guilds; }

		void CreateGuild(const uint64 id, const String name, const uint64 leaderGuid, const std::vector<GuildRank>& ranks, const std::vector<GuildMember>& member) override
		{
			Write("create " + std::to_string(id) + " " + name + " " + std::to_string(leaderGuid) + " ranks " + std::to_string(ranks.size())
				+ " members " + std::to_string(member.size()) + " " + member.at(0).name + "/" + std::to_string(member.at(0).rank));
		}

		void AddGuildMember(const uint64 guildId, const uint64 memberGuid, const uint32 rank) override
		{
			Write("add " + std::to_string(guildId) + " " + std::to_string(memberGuid) + " rank " + std::to_string(rank));
		}

		void RemoveGuildMember(const uint64 guildId, const uint64 memberGuid) override { Write("remove " + std::to_string(guildId) + " " + std::to_string(memberGuid)); }
		void DisbandGuild(const uint64 guildId) override { Write("disband " + std::to_string(guildId)); }

		void SetGuildMemberRank(const uint64 guildId, const uint64 memberGuid, const uint32 rank) override
		{
			Write("rank " + std::to_string(guildId) + " " + std::to_string(memberGuid) + " " + std::to_string(rank));
		}

		void SetGuildMotd(const uint64 guildId, const String& motd) override { Write("motd " + std::to_string(guildId) + " " + motd); }
	};

	struct GuildFixture : MessageBusFixture
	{
		MemoryGuildDatabase database;

		/// Answers of the database that have not arrived yet, if they are held back.
		std::vector<std::function<void()>> held;
		bool holdsAnswers = false;

		/// What the work was ordered by. Only work with the same key keeps its order.
		std::set<uint64> databaseKeys;

		AsyncGuildDatabase asyncDatabase{
			[this](const uint64 key, std::function<void(IGuildDatabase&)> work) { databaseKeys.insert(key); work(database); },
			[this](std::function<void()> result) { holdsAnswers ? held.push_back(std::move(result)) : queue.push_back(std::move(result)); } };

		/// The real one, because it is what the service asks and hears.
		SessionNumbers numbers;
		std::unique_ptr<DirectoryService> directory = std::make_unique<DirectoryService>(bus, numbers.GetRaise());
		GuildService guilds{ bus, asyncDatabase };

		/// What the workers were told, in readable form, each starting with the worker.
		Lines log;

		/// The guild of every character, as published.
		std::map<uint64, uint64> known;

		explicit GuildFixture(const std::vector<GuildData>& moreGuilds = {})
		{
			database.guilds->insert(database.guilds->end(), moreGuilds.begin(), moreGuilds.end());
			for (const WorkerId worker : { LocalWorker, OtherWorker })
			{
				Listen(worker, std::to_string(worker) + ": ");
			}
			bus.Subscribe<GuildChanged>(Endpoint::Service(ServiceId::Placement), [this](const GuildChanged& event)
			{
				for (const uint64 character : event.characters)
				{
					known[character] = event.guild;
				}
			});
			guilds.Load();
			Deliver();
		}

		void Listen(const WorkerId worker, const std::string& prefix)
		{
			const Endpoint self = Endpoint::Worker(worker);
			const auto add = [this, prefix](const uint64 character, const std::string& text) { log.push_back(prefix + (character ? std::to_string(character) + " " : "") + text); };
			bus.Handle<GuildMembership>(self, [add](Endpoint, const GuildMembership& message)
			{
				add(message.character, "/" + std::to_string(message.session) + " in " + std::to_string(message.guild));
			});
			bus.Handle<GuildWorkers>(self, [add](Endpoint, const GuildWorkers& message) { add(0, "workers of " + std::to_string(message.guild) + ":" + Join(message.workers)); });
			bus.Handle<GuildResult>(self, [add](Endpoint, const GuildResult& message)
			{
				const char* const commands[] = { "invite", "remove", "promote", "demote", "leader", "motd", "leave", "disband" };
				const char* const results[] = { "ok", "no guild", "in this guild", "not allowed", "not found", "in other guild", "pending" };
				add(message.character, std::string(commands[message.command]) + ": " + results[message.result] + " '" + message.name + "'");
			});
			bus.Handle<GuildInvitation>(self, [add](Endpoint, const GuildInvitation& message) { add(message.character, "invited by " + message.inviter + " to " + message.guildName); });
			bus.Handle<GuildInvitationDeclined>(self, [add](Endpoint, const GuildInvitationDeclined& message) { add(message.character, "declined by " + message.name); });
			bus.Handle<GuildEventOccurred>(self, [add](Endpoint, const GuildEventOccurred& message)
			{
				const char* const events[] = { "promotion", "demotion", "motd", "joined", "left", "removed", "leader", "disbanded", "logged in", "logged out" };
				std::string line = events[message.event];
				for (const String& argument : message.arguments)
				{
					line += " '" + argument + "'";
				}
				add(0, line + " for" + Join(message.recipients));
			});
			bus.Handle<GuildText>(self, [add](Endpoint, const GuildText& message)
			{
				add(message.sender, std::string(message.isOfficerChat ? "to officers" : "to guild") + " '" + message.text + "' for" + Join(message.recipients));
			});
			bus.Handle<RemovedFromGuild>(self, [add](Endpoint, const RemovedFromGuild& message) { add(message.character, "removed by " + message.remover); });
			bus.Handle<GuildRoster>(self, [add](Endpoint, const GuildRoster& message)
			{
				std::string line = "roster '" + message.motd + "' " + std::to_string(message.ranks.size()) + " ranks";
				for (const GuildRosterEntry& entry : message.members)
				{
					line += " " + entry.name + "#" + std::to_string(entry.character) + (entry.isOnline ? "+" : "-") + std::to_string(entry.rank) + "(" + std::to_string(entry.level)
						+ "," + std::to_string(entry.raceId) + "," + std::to_string(entry.classId) + ")";
				}
				add(message.character, line);
			});
		}

		template<class T>
		void Send(T message, const ServiceId service = ServiceId::Guilds, const WorkerId worker = LocalWorker)
		{
			bus.Send(Endpoint::Worker(worker), Endpoint::Service(service), std::move(message));
			Deliver();
		}

		static CharacterProfile GetProfile(const uint64 character)
		{
			switch (character)
			{
			case Lea: return { "Lea", 11, 5, 6 };
			case Otto: return { "Otto", 9, 5, 6 };
			case Ina: return { "Ina", 1, 5, 6 };
			default: return { character == Sven ? "Sven" : "Char" + std::to_string(character), 3, 5, 6 };
			}
		}

		void GoOnline(const uint64 character, const WorkerId worker = LocalWorker, const uint64 session = 1)
		{
			Send(CharacterEntered{ character, session, GetProfile(character) }, ServiceId::Directory, worker);
		}

		void LogIn(const uint64 character, const WorkerId worker = LocalWorker, const uint64 session = 1)
		{
			GoOnline(character, worker, session);
			Send(CharacterReachedWorld{ character, session }, ServiceId::Directory, worker);
		}

		void LogOut(const uint64 character, const WorkerId worker = LocalWorker, const uint64 session = 1)
		{
			Send(CharacterLeft{ character, session }, ServiceId::Directory, worker);
		}

		/// All members and a stranger are online.
		void LogInAll()
		{
			LogIn(Lea);
			LogIn(Otto, OtherWorker);
			LogIn(Ina);
			LogIn(Sven, OtherWorker);
			TakeLog();
		}

		void ReleaseAnswers()
		{
			for (auto& answer : std::exchange(held, {}))
			{
				queue.push_back(std::move(answer));
			}
			Deliver();
		}

		std::string GetRoster()
		{
			TakeLog();
			Send(AskGuildRoster{ Lea });
			const Lines lines = TakeLog();
			return lines.size() == 1 ? lines[0] : "no roster";
		}

		Lines TakeLog() { return std::exchange(log, {}); }
	};
}

TEST_CASE("All guilds are published after loading", "[guild]")
{
	GuildFixture f;
	CHECK(f.guilds.IsLoaded());
	CHECK(f.known == std::map<uint64, uint64>{ { Lea, Owls }, { Otto, Owls }, { Ina, Owls } });
}

TEST_CASE("Guilds that cannot be loaded stop the start", "[guild]")
{
	MessageBusFixture f;
	MemoryGuildDatabase database;
	AsyncGuildDatabase asyncDatabase{ [&database](uint64, std::function<void(IGuildDatabase&)> work) { work(database); },
		[&f](std::function<void()> result) { f.queue.push_back(std::move(result)); } };
	GuildService guilds{ f.bus, asyncDatabase };

	SECTION("Nothing was read") { database.guilds = std::nullopt; }
	SECTION("Two with one id") { database.guilds->push_back({ Owls, "Bears", Sven, "", {}, {} }); }
	SECTION("Two with one name") { database.guilds->push_back({ 8, "Owls", Sven, "", {}, {} }); }

	guilds.Load();
	CHECK_THROWS(f.Deliver());
	CHECK_FALSE(guilds.IsLoaded());
}

TEST_CASE("Logging in tells the worker the guild and the others about it", "[guild]")
{
	GuildFixture f;
	f.GoOnline(Lea);
	CHECK(f.TakeLog() == Lines{ "1: 1 /1 in 7", "1: workers of 7: 1" });
	f.Send(CharacterReachedWorld{ Lea, 1 }, ServiceId::Directory);
	CHECK(f.log.empty());

	f.GoOnline(Otto, OtherWorker, 4);
	CHECK(f.TakeLog() == Lines{ "2: 2 /4 in 7", "1: workers of 7: 1 2", "2: workers of 7: 1 2" });
	f.Send(CharacterReachedWorld{ Otto, 4 }, ServiceId::Directory, OtherWorker);
	CHECK(f.TakeLog() == Lines{ "1: logged in 'Otto' for 1" });

	f.LogIn(Ina);
	CHECK(f.TakeLog() == Lines{ "1: 3 /1 in 7", "1: workers of 7: 1 2", "1: logged in 'Ina' for 1", "2: logged in 'Ina' for 2" });
	f.LogIn(Sven);
	CHECK(f.TakeLog() == Lines{ "1: 9 /1 in 0" });
}

TEST_CASE("Logging out tells the others", "[guild]")
{
	GuildFixture f;
	f.LogInAll();
	f.LogOut(Otto, OtherWorker);
	CHECK(f.TakeLog() == Lines{ "1: workers of 7: 1", "1: logged out 'Otto' for 3 1" });
	f.LogOut(Ina);
	CHECK(f.TakeLog() == Lines{ "1: logged out 'Ina' for 1" });

	// The login did not go on.
	f.GoOnline(Ina);
	f.TakeLog();
	f.LogOut(Ina);
	CHECK(f.log.empty());
}

TEST_CASE("A newer session of a guild member takes over quietly", "[guild]")
{
	GuildFixture f;
	f.LogInAll();

	SECTION("On another worker")
	{
		f.LogIn(Otto, LocalWorker);
		CHECK(f.TakeLog() == Lines{ "1: 2 /1 in 7", "1: workers of 7: 1", "1: workers of 7: 1" });
		f.LogOut(Otto, OtherWorker);
		CHECK(f.log.empty());
	}

	SECTION("On the same worker")
	{
		f.LogIn(Otto, OtherWorker, 2);
		CHECK(f.TakeLog() == Lines{ "2: 2 /2 in 7", "2: workers of 7: 1 2" });
		f.LogOut(Otto, OtherWorker, 1);
		CHECK(f.log.empty());
	}

	f.Send(SayInGuild{ Lea, 0, "hi" });
	std::string all;
	for (const std::string& line : f.TakeLog())
	{
		all += line + ";";
	}
	CHECK(all.find("2") != std::string::npos);
}

TEST_CASE("The roster has the level and state of members who are online", "[guild]")
{
	GuildFixture f;
	f.LogIn(Lea);
	CHECK(f.GetRoster() == "1: 1 roster 'Hello' 5 ranks Ina#3-4(1,5,6) Otto#2-1(9,5,6) Lea#1+0(11,5,6)");

	f.LogIn(Ina);
	f.Send(CharacterLeveled{ Ina, 1, 2 }, ServiceId::Directory);
	f.LogOut(Ina);
	CHECK(f.GetRoster() == "1: 1 roster 'Hello' 5 ranks Ina#3-4(2,5,6) Otto#2-1(9,5,6) Lea#1+0(11,5,6)");

	f.LogIn(Sven);
	f.TakeLog();
	f.Send(AskGuildRoster{ Sven });
	CHECK(f.log.empty());
}

TEST_CASE("An invitation to a guild", "[guild]")
{
	GuildFixture f;
	f.LogInAll();
	f.LogIn(20);
	f.TakeLog();

	SECTION("Reaches the invited one, who joins with the lowest rank")
	{
		f.Send(CharacterLeveled{ Sven, 1, 4 }, ServiceId::Directory, OtherWorker);
		f.Send(InviteToGuild{ Lea, "Sven" });
		CHECK(f.TakeLog() == Lines{ "2: 9 invited by Lea to Owls", "1: 1 invite: ok 'Sven'" });
		f.Send(AcceptGuildInvitation{ Sven });
		CHECK(f.TakeLog() == Lines{ "2: 9 /1 in 7", "2: workers of 7: 1 2", "1: joined 'Sven' for 3 1", "2: joined 'Sven' for 2" });
		CHECK(f.known[Sven] == Owls);
		CHECK(f.database.writes == Lines{ "add 7 9 rank 4" });
		CHECK(f.GetRoster() == "1: 1 roster 'Hello' 5 ranks Ina#3+4(1,5,6) Otto#2+1(9,5,6) Lea#1+0(11,5,6) Sven#9+4(4,5,6)");

		// A second click
		f.Send(AcceptGuildInvitation{ Sven });
		CHECK(f.log.empty());
		CHECK(f.database.writes.size() == 1);
	}

	SECTION("Is refused with a reason")
	{
		f.Send(InviteToGuild{ Sven, "Char20" });
		f.Send(InviteToGuild{ Ina, "Char20" });
		f.Send(InviteToGuild{ Lea, "Nobody" });
		f.Send(InviteToGuild{ Lea, "Ina" });
		CHECK(f.TakeLog() == Lines{ "2: 9 invite: no guild ''", "1: 3 invite: not allowed ''", "1: 1 invite: not found 'Nobody'", "1: 1 invite: in this guild 'Ina'" });

		f.Send(InviteToGuild{ Lea, "Sven" });
		f.TakeLog();
		f.Send(InviteToGuild{ Otto, "Sven" });
		CHECK(f.TakeLog() == Lines{ "2: 2 invite: pending 'Sven'" });

		f.Send(CreateGuild{ 20, "Bears" });
		f.TakeLog();
		f.Send(InviteToGuild{ Lea, "Char20" });
		CHECK(f.TakeLog() == Lines{ "1: 1 invite: in other guild 'Char20'" });
	}

	SECTION("Can be declined")
	{
		f.Send(InviteToGuild{ Lea, "Sven" });
		f.TakeLog();
		f.Send(DeclineGuildInvitation{ Sven });
		CHECK(f.TakeLog() == Lines{ "1: 1 declined by Sven" });
		f.Send(DeclineGuildInvitation{ Sven });
		f.Send(AcceptGuildInvitation{ Sven });
		CHECK(f.log.empty());
		CHECK(f.known[Sven] == 0);
	}

	SECTION("Ends with the session of the invited one, but not with an older one")
	{
		f.LogIn(Sven, OtherWorker, 2);
		f.Send(InviteToGuild{ Lea, "Sven" });
		f.LogOut(Sven, OtherWorker, 1);
		f.TakeLog();
		f.Send(InviteToGuild{ Otto, "Sven" });
		CHECK(f.TakeLog() == Lines{ "2: 2 invite: pending 'Sven'" });

		f.LogOut(Sven, OtherWorker, 2);
		f.LogIn(Sven);
		f.TakeLog();
		f.Send(AcceptGuildInvitation{ Sven });
		CHECK(f.log.empty());
	}

	SECTION("Ends with the guild")
	{
		f.Send(InviteToGuild{ Lea, "Sven" });
		f.Send(DisbandGuild{ Lea });
		f.TakeLog();
		f.Send(AcceptGuildInvitation{ Sven });
		CHECK(f.log.empty());
		CHECK(f.known[Sven] == 0);
	}

	SECTION("Is worth nothing after founding a guild")
	{
		f.holdsAnswers = true;
		f.Send(CreateGuild{ Sven, "Bears" });
		f.Send(InviteToGuild{ Lea, "Sven" });

		SECTION("Before it is stored") { f.Send(AcceptGuildInvitation{ Sven }); }
		SECTION("After it is stored") {}

		f.ReleaseAnswers();
		// It is not pending any more either.
		f.TakeLog();
		f.Send(InviteToGuild{ Otto, "Sven" });
		CHECK(f.TakeLog() == Lines{ "2: 2 invite: in other guild 'Sven'" });

		f.Send(AcceptGuildInvitation{ Sven });
		CHECK(f.known[Sven] == 8);
		CHECK(f.database.writes.size() == 1);
	}

	SECTION("Is dropped if the inviter may not invite any more")
	{
		f.bus.Send(Endpoint::Worker(OtherWorker), Endpoint::Service(ServiceId::Guilds), InviteToGuild{ Otto, "Sven" });
		f.bus.Send(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Guilds), ChangeGuildRank{ Lea, "Otto", 0 });
		f.Deliver();
		CHECK(f.log.size() == 2);
		f.TakeLog();
		f.Send(AcceptGuildInvitation{ Sven });
		CHECK(f.log.empty());
	}
}

TEST_CASE("An invitation without an answer of the directory reports PlayerNotFound", "[guild]")
{
	GuildFixture f;
	f.LogInAll();
	f.bus.Send(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Guilds), InviteToGuild{ Lea, "Sven" });

	// The guild service has asked, and the question gets lost.
	f.queue.front()();
	f.queue.pop_front();
	REQUIRE(f.queue.size() == 1);
	f.queue.clear();
	f.now += DefaultRequestLimit;
	f.bus.Update();
	f.Deliver();
	CHECK(f.log == Lines{ "1: 1 invite: not found 'Sven'" });
}

TEST_CASE("Removing a member of a guild", "[guild]")
{
	GuildFixture f;
	f.LogInAll();

	SECTION("Tells it, its worker and the others")
	{
		f.Send(RemoveFromGuild{ Lea, "otto" });
		CHECK(f.TakeLog() == Lines{ "2: 2 /1 in 0", "1: workers of 7: 1", "1: removed 'Otto' for 3 1", "2: 2 removed by Lea" });
		CHECK(f.known[Otto] == 0);
		CHECK(f.database.writes == Lines{ "remove 7 2" });

		// Gone before it could leave.
		f.Send(LeaveGuild{ Otto });
		CHECK(f.TakeLog() == Lines{ "2: 2 leave: no guild ''" });
	}

	SECTION("Works while it is offline")
	{
		f.LogOut(Otto, OtherWorker);
		f.TakeLog();
		f.Send(RemoveFromGuild{ Lea, "Otto" });
		CHECK(f.TakeLog() == Lines{ "1: removed 'Otto' for 3 1" });
		CHECK(f.database.writes == Lines{ "remove 7 2" });
	}

	SECTION("Is refused with a reason")
	{
		f.Send(RemoveFromGuild{ Sven, "Ina" });
		f.Send(RemoveFromGuild{ Ina, "Otto" });
		f.Send(RemoveFromGuild{ Lea, "Sven" });
		f.Send(RemoveFromGuild{ Otto, "Lea" });
		CHECK(f.TakeLog() == Lines{ "2: 9 remove: no guild ''", "1: 3 remove: not allowed ''", "1: 1 remove: not found 'Sven'", "2: 2 remove: not allowed ''" });
		CHECK(f.database.writes.empty());
	}
}

TEST_CASE("Changing the rank of a guild member", "[guild]")
{
	GuildFixture f;
	f.LogInAll();

	SECTION("Two promotions right after each other raise by two ranks")
	{
		f.bus.Send(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Guilds), ChangeGuildRank{ Lea, "ina", 1 });
		f.bus.Send(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Guilds), ChangeGuildRank{ Lea, "ina", 1 });
		f.Deliver();
		CHECK(f.TakeLog() == Lines{ "1: promotion 'Lea' 'Ina' 'Member' for 3 1", "2: promotion 'Lea' 'Ina' 'Member' for 2",
			"1: promotion 'Lea' 'Ina' 'Veteran' for 3 1", "2: promotion 'Lea' 'Ina' 'Veteran' for 2" });
		CHECK(f.database.writes == Lines{ "rank 7 3 3", "rank 7 3 2" });
	}

	SECTION("Lowering")
	{
		f.Send(ChangeGuildRank{ Lea, "Otto", 0 });
		CHECK(f.TakeLog() == Lines{ "1: demotion 'Lea' 'Otto' 'Veteran' for 3 1", "2: demotion 'Lea' 'Otto' 'Veteran' for 2" });
		CHECK(f.database.writes == Lines{ "rank 7 2 2" });
	}

	SECTION("Is refused with a reason")
	{
		f.Send(ChangeGuildRank{ Sven, "Ina", 1 });
		f.Send(ChangeGuildRank{ Ina, "Otto", 0 });
		f.Send(ChangeGuildRank{ Lea, "Sven", 1 });
		f.Send(ChangeGuildRank{ Lea, "Otto", 1 });
		CHECK(f.TakeLog() == Lines{ "2: 9 promote: no guild ''", "1: 3 demote: not allowed ''", "1: 1 promote: not found 'Sven'", "1: 1 promote: not allowed ''" });

		// Only for the last rank the name comes along.
		f.Send(ChangeGuildRank{ Lea, "Ina", 0 });
		f.Send(ChangeGuildRank{ Ina, "Ina", 0 });
		f.Send(ChangeGuildRank{ Otto, "Lea", 0 });
		CHECK(f.TakeLog() == Lines{ "1: 1 demote: not allowed 'Ina'", "1: 3 demote: not allowed ''", "2: 2 demote: not allowed ''" });
		CHECK(f.database.writes.empty());
	}
}

TEST_CASE("Leaving a guild", "[guild]")
{
	GuildFixture f;
	f.LogInAll();

	SECTION("A member goes alone")
	{
		f.Send(LeaveGuild{ Ina });
		CHECK(f.TakeLog() == Lines{ "1: 3 leave: ok ''", "1: 3 /1 in 0", "1: left 'Ina' for 1", "2: left 'Ina' for 2" });
		CHECK(f.known[Ina] == 0);
		CHECK(f.known[Lea] == Owls);
		CHECK(f.database.writes == Lines{ "remove 7 3" });
	}

	SECTION("The leader takes the guild along")
	{
		f.Send(LeaveGuild{ Lea });
		CHECK(f.TakeLog() == Lines{ "1: disbanded for 3 1", "2: disbanded for 2", "1: 3 /1 in 0", "2: 2 /1 in 0", "1: 1 /1 in 0" });
		CHECK(f.known == std::map<uint64, uint64>{ { Lea, 0 }, { Otto, 0 }, { Ina, 0 } });
		CHECK(f.database.writes == Lines{ "disband 7" });
	}
}

TEST_CASE("Only the leader disbands a guild", "[guild]")
{
	GuildFixture f;
	f.LogInAll();
	f.Send(DisbandGuild{ Otto });
	f.Send(DisbandGuild{ Sven });
	CHECK(f.TakeLog() == Lines{ "2: 2 disband: not allowed ''", "2: 9 disband: no guild ''" });

	f.LogOut(Ina);
	f.TakeLog();
	f.Send(DisbandGuild{ Lea });
	CHECK(f.TakeLog() == Lines{ "1: disbanded for 1", "2: disbanded for 2", "2: 2 /1 in 0", "1: 1 /1 in 0" });
	CHECK(f.known[Ina] == 0);

	// The name is free again, and nobody is left behind.
	f.Send(CreateGuild{ Sven, "Owls" });
	CHECK(f.TakeLog() == Lines{ "2: 9 /1 in 8", "2: workers of 8: 2" });
	f.LogIn(Ina);
	f.LogOut(Otto, OtherWorker);
	CHECK(f.TakeLog() == Lines{ "1: 3 /1 in 0" });
}

TEST_CASE("Writing to a guild reaches who may read it, one message per worker", "[guild]")
{
	GuildFixture f;
	f.LogInAll();
	f.Send(SayInGuild{ Ina, 0, "hi" });
	CHECK(f.TakeLog() == Lines{ "1: 3 to guild 'hi' for 3 1", "2: 3 to guild 'hi' for 2" });
	f.Send(SayInGuild{ Lea, 1, "psst" });
	CHECK(f.TakeLog() == Lines{ "1: 1 to officers 'psst' for 1", "2: 1 to officers 'psst' for 2" });

	f.Send(SayInGuild{ Ina, 1, "psst" });
	f.Send(SayInGuild{ Sven, 0, "hi" });
	CHECK(f.log.empty());
}

TEST_CASE("The message of the day of a guild", "[guild]")
{
	GuildFixture f;
	f.LogInAll();
	f.Send(SetGuildMotd{ Otto, "Raid at eight" });
	CHECK(f.TakeLog() == Lines{ "1: motd 'Raid at eight' for 3 1", "2: motd 'Raid at eight' for 2" });
	CHECK(f.database.writes == Lines{ "motd 7 Raid at eight" });

	f.Send(SetGuildMotd{ Ina, "No" });
	f.Send(SetGuildMotd{ Sven, "No" });
	CHECK(f.log.empty());
	CHECK(f.GetRoster().find("'Raid at eight'") != std::string::npos);
}

TEST_CASE("Founding a guild", "[guild]")
{
	GuildFixture f;
	f.LogInAll();
	f.LogIn(20);
	f.TakeLog();

	SECTION("Stores it with its founder")
	{
		f.Send(CreateGuild{ Sven, "Bears" });
		CHECK(f.TakeLog() == Lines{ "2: 9 /1 in 8", "2: workers of 8: 2" });
		CHECK(f.known[Sven] == 8);
		CHECK(f.database.writes == Lines{ "create 8 Bears 9 ranks 5 members 1 Sven/0" });
	}

	SECTION("Neither the name nor the founder counts twice while it is being stored")
	{
		f.holdsAnswers = true;
		f.Send(CreateGuild{ Sven, "Bears" });
		f.Send(CreateGuild{ 20, "Bears" });
		f.Send(CreateGuild{ Sven, "Wolves" });
		CHECK(f.log.empty());
		f.ReleaseAnswers();
		CHECK(f.database.writes.size() == 1);
		CHECK(f.known[Sven] == 8);
		CHECK_FALSE(f.known.contains(20));
	}

	SECTION("Is not possible with a name that exists, in a guild or offline")
	{
		f.Send(CreateGuild{ Sven, "Owls" });
		f.Send(CreateGuild{ Ina, "Bears" });
		f.Send(CreateGuild{ 21, "Bears" });
		CHECK(f.log.empty());
		CHECK(f.database.writes.empty());
	}

	SECTION("Can be tried again after a failure")
	{
		f.database.writeFails = true;
		f.Send(CreateGuild{ Sven, "Bears" });
		CHECK(f.log.empty());
		CHECK_FALSE(f.known.contains(Sven));
		f.database.writeFails = false;
		f.Send(CreateGuild{ Sven, "Bears" });
		CHECK(f.known[Sven] == 9);
	}

	SECTION("Goes on if the founder is offline meanwhile")
	{
		f.holdsAnswers = true;
		f.Send(CreateGuild{ Sven, "Bears" });
		f.LogOut(Sven, OtherWorker);
		f.ReleaseAnswers();
		CHECK(f.log.empty());
		f.LogIn(Sven);
		CHECK(f.TakeLog() == Lines{ "1: 9 /1 in 8", "1: workers of 8: 1" });
	}
}

TEST_CASE("A deleted character leaves its guild", "[guild]")
{
	GuildFixture f;
	f.LogIn(Otto, OtherWorker);
	f.TakeLog();
	f.Send(DeleteCharacter{ Sven }, ServiceId::Directory);
	CHECK(f.log.empty());
	f.Send(DeleteCharacter{ Ina }, ServiceId::Directory);
	CHECK(f.TakeLog() == Lines{ "2: left 'Ina' for 2" });
	CHECK(f.database.writes == Lines{ "remove 7 3" });
	CHECK(f.known[Ina] == 0);

	// The leader takes the guild along.
	f.Send(DeleteCharacter{ Lea }, ServiceId::Directory);
	CHECK(f.TakeLog() == Lines{ "2: disbanded for 2", "2: 2 /1 in 0" });
	CHECK(f.database.writes == Lines{ "remove 7 3", "disband 7" });
}

TEST_CASE("A change of a guild that cannot be stored counts until the restart", "[guild]")
{
	GuildFixture f;
	f.LogInAll();
	f.database.writeFails = true;
	f.Send(ChangeGuildRank{ Lea, "Ina", 1 });
	f.Send(RemoveFromGuild{ Lea, "Otto" });
	CHECK(f.GetRoster() == "1: 1 roster 'Hello' 5 ranks Ina#3+3(1,5,6) Lea#1+0(11,5,6)");
	f.Send(DisbandGuild{ Lea });
	CHECK(f.known[Lea] == 0);
}

TEST_CASE("A character that is stored in two guilds is in one of them", "[guild]")
{
	// What a refused write can leave behind. Ina is in both, and Otto leads the second one.
	GuildFixture f({ { 8, "Bears", Otto, "", GetDefaultGuildRanks(), { { Otto, 0, "Otto", 9, 5, 6 }, { Ina, 4, "Ina", 1, 5, 6 } } } });
	CHECK(f.known == std::map<uint64, uint64>{ { Lea, Owls }, { Otto, 8 }, { Ina, Owls } });

	f.LogInAll();
	CHECK(f.GetRoster() == "1: 1 roster 'Hello' 5 ranks Ina#3+4(1,5,6) Lea#1+0(11,5,6)");
	f.Send(RemoveFromGuild{ Otto, "Ina" });
	CHECK(f.TakeLog() == Lines{ "2: 2 remove: not found 'Ina'" });

	f.Send(RemoveFromGuild{ Lea, "Ina" });
	f.LogOut(Ina);
	f.LogOut(Lea);
	f.LogOut(Otto, OtherWorker);
	CHECK(f.known[Ina] == 0);
	CHECK(f.known[Otto] == 8);
}

TEST_CASE("Changes of all guilds are written in the order they were made", "[guild]")
{
	// Leaving one guild and founding or joining another one must not overtake each other.
	GuildFixture f;
	f.LogInAll();
	f.databaseKeys.clear();
	f.Send(DisbandGuild{ Lea });
	f.Send(CreateGuild{ Lea, "Owls" });
	f.Send(InviteToGuild{ Lea, "Ina" });
	f.Send(AcceptGuildInvitation{ Ina });
	CHECK(f.database.writes.size() == 3);
	CHECK(f.databaseKeys.size() == 1);
}

TEST_CASE("The name of a guild can be asked for", "[guild]")
{
	GuildFixture f;
	const auto ask = [&f](const uint64 guild)
	{
		std::string name = "no answer";
		f.bus.Request(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Guilds), FindGuild{ guild },
			[&name](const std::optional<GuildFound>& found) { name = !found ? "no answer" : found->exists ? found->name : "none"; });
		f.Deliver();
		return name;
	};
	CHECK(ask(Owls) == "Owls");
	CHECK(ask(8) == "none");
}

TEST_CASE("A renamed member has the new name in the roster", "[guild]")
{
	GuildFixture f;
	f.LogIn(Lea);
	f.LogIn(Otto, OtherWorker);
	f.TakeLog();

	f.Send(RenameCharacter{ Ina, "Irma" }, ServiceId::Directory);
	const Lines log = f.TakeLog();
	REQUIRE(log.size() == 2);
	for (const std::string& line : log)
	{
		CHECK(line.find("roster") != std::string::npos);
		CHECK(line.find("Irma#3") != std::string::npos);
		CHECK(line.find("Ina") == std::string::npos);
	}

	f.Send(RemoveFromGuild{ Lea, "Irma" });
	CHECK(f.GetRoster().find("Irma") == std::string::npos);
}

TEST_CASE("A new hub tells the workers the guilds without announcing anybody", "[guild]")
{
	GuildFixture f;
	const auto entry = [](const uint64 character) { return CharactersReturned::Entry{ character, 1, GuildFixture::GetProfile(character), true }; };
	f.Send(CharactersReturned{ { entry(Lea), entry(Ina), entry(Sven) } }, ServiceId::Directory);
	f.Send(CharactersReturned{ { entry(Otto) } }, ServiceId::Directory, OtherWorker);
	CHECK(f.TakeLog().empty());

	f.guilds.OnServicesOpen();
	f.Deliver();
	Lines log = f.TakeLog();
	std::ranges::sort(log);
	CHECK(log == Lines{ "1: 1 /1 in 7", "1: 3 /1 in 7", "1: 9 /1 in 0", "1: workers of 7: 1 2", "2: 2 /1 in 7", "2: workers of 7: 1 2" });

	f.LogOut(Otto, OtherWorker);
	CHECK(f.TakeLog() == Lines{ "1: workers of 7: 1", "1: logged out 'Otto' for 3 1" });
}
