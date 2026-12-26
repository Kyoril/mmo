// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "message_bus_fixture.h"
#include "session_numbers.h"

#include "realm_server/services/directory/directory_service.h"
#include "realm_server/services/groups/group_service.h"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	constexpr WorkerId OtherWorker = 2;

	// Anna leads group 7 with Bert, who plays on the other worker, and Carl. Dora and Emil are strangers.
	constexpr uint64 Party = 7;
	constexpr uint64 Anna = 1;
	constexpr uint64 Bert = 2;
	constexpr uint64 Carl = 3;
	constexpr uint64 Dora = 4;
	constexpr uint64 Emil = 5;

	using Lines = std::vector<std::string>;

	String GetName(const uint64 character)
	{
		const char* const names[] = { "Anna", "Bert", "Carl", "Dora", "Emil" };
		return character <= 5 ? names[character - 1] : "Char" + std::to_string(character);
	}

	GroupData MakeData(const uint64 id, const uint64 leader, const std::vector<uint64>& members)
	{
		GroupData data;
		data.id = id;
		data.leaderGuid = leader;
		for (const uint64 member : members)
		{
			data.members.push_back({ member, GetName(member) });
		}
		return data;
	}

	/// Records what is written.
	struct MemoryGroupDatabase final : IGroupDatabase
	{
		std::optional<std::vector<GroupData>> groups;
		Lines writes;
		bool writeFails = false;

		void Write(const std::string& what, const std::vector<uint64>& numbers)
		{
			if (writeFails)
			{
				throw std::runtime_error("write failed");
			}

			std::string line = what;
			for (const uint64 number : numbers)
			{
				line += " " + std::to_string(number);
			}
			writes.push_back(line);
		}

		std::optional<std::vector<GroupData>> LoadGroups() override { return groups; }
		void CreateGroup(const uint64 id, const uint64 leader, const uint8 method, const uint8 threshold) override { Write("create", { id, leader, method, threshold }); }
		void SetGroupLootMethod(const uint64 id, const uint8 method, const uint64 master, const uint8 threshold) override { Write("loot", { id, method, master, threshold }); }
		void SetGroupLeader(const uint64 id, const uint64 leader) override { Write("leader", { id, leader }); }
		void AddGroupMember(const uint64 id, const uint64 member) override { Write("add", { id, member }); }
		void RemoveGroupMember(const uint64 id, const uint64 member) override { Write("remove", { id, member }); }
		void DisbandGroup(const uint64 id) override { Write("disband", { id }); }
	};

	struct GroupFixture : MessageBusFixture
	{
		MemoryGroupDatabase database;

		/// What the work was ordered by. Only work with the same key keeps its order.
		std::set<uint64> databaseKeys;
		AsyncGroupDatabase asyncDatabase{
			[this](const uint64 key, std::function<void(IGroupDatabase&)> work) { databaseKeys.insert(key); work(database); },
			[this](std::function<void()> result) { queue.push_back(std::move(result)); } };

		/// The real one, because it is what the service asks and hears.
		SessionNumbers numbers;
		DirectoryService directory{ bus, numbers.GetRaise() };
		GroupService groups{ bus, asyncDatabase };

		/// What the workers were told, in readable form, each starting with the worker.
		Lines log;

		/// What placement was told.
		Lines published;
		GameTime time = 5000;

		explicit GroupFixture(std::vector<GroupData> loaded = { MakeData(Party, Anna, { Anna, Bert, Carl }) })
		{
			database.groups = std::move(loaded);
			for (const WorkerId worker : { LocalWorker, OtherWorker })
			{
				Listen(worker, std::to_string(worker) + ": ");
			}
			bus.Subscribe<GroupChanged>(Endpoint::Service(ServiceId::Placement), [this](const GroupChanged& event)
			{
				std::string line = std::to_string(event.group) + " led by " + std::to_string(event.leader) + ":";
				for (const uint64 member : event.members)
				{
					line += " " + std::to_string(member);
				}
				published.push_back(line);
			});
			groups.Load();
			Deliver();
			groups.Update(time);
		}

		static std::string Describe(const GroupRoster& roster)
		{
			std::string line = "group " + std::to_string(roster.group) + " loot " + std::to_string(roster.lootMethod) + "/" + std::to_string(roster.lootMaster) + "/" + std::to_string(roster.lootThreshold) + ":";
			for (const GroupMember& member : roster.members)
			{
				line += " " + member.name + (member.character == roster.leader ? "*" : "") + (member.isOnline ? "@" + std::to_string(member.worker) : "");
			}
			return line;
		}

		void Listen(const WorkerId worker, const std::string& prefix)
		{
			const Endpoint self = Endpoint::Worker(worker);
			const auto add = [this, prefix](const std::string& text) { log.push_back(prefix + text); };
			bus.Handle<GroupRoster>(self, [add](Endpoint, const GroupRoster& message) { add(Describe(message)); });
			bus.Handle<GroupDisbanded>(self, [add](Endpoint, const GroupDisbanded& message) { add("group " + std::to_string(message.group) + (message.isSilent ? " silently" : "") + " disbanded"); });
			bus.Handle<GroupInvitation>(self, [add](Endpoint, const GroupInvitation& message) { add(GetName(message.character) + " invited by " + message.inviter); });
			bus.Handle<GroupInvitationDeclined>(self, [add](Endpoint, const GroupInvitationDeclined& message) { add(GetName(message.character) + " declined by " + message.name); });
			bus.Handle<GroupResult>(self, [add](Endpoint, const GroupResult& message)
			{
				const char* const operations[] = { "invite", "leave", "disband" };
				const char* const results[] = { "ok", "yourself", "not found", "not in party", "?", "full", "has group", "no group", "not leader" };
				add(GetName(message.character) + " " + operations[message.operation] + ": " + results[message.result] + " '" + message.name + "'");
			});
		}

		template<class T>
		void Send(T message, const ServiceId service = ServiceId::Groups, const WorkerId worker = LocalWorker)
		{
			bus.Send(Endpoint::Worker(worker), Endpoint::Service(service), std::move(message));
			Deliver();
		}

		/// @returns The answer.
		std::string Open(const uint64 character, const WorkerId worker = LocalWorker, const uint64 session = 1)
		{
			std::string answer = "nothing";
			bus.Request(Endpoint::Worker(worker), Endpoint::Service(ServiceId::Groups), OpenGroup{ character, session },
				[&answer](const std::optional<GroupRoster>& roster) { answer = roster ? Describe(*roster) : "no answer"; });
			Deliver();
			return answer;
		}

		void Enter(const uint64 character, const WorkerId worker = LocalWorker, const uint64 session = 1)
		{
			Send(CharacterEntered{ character, session, { GetName(character), 1, 1, 1 } }, ServiceId::Directory, worker);
		}

		void Reach(const uint64 character, const WorkerId worker = LocalWorker, const uint64 session = 1)
		{
			Send(CharacterReachedWorld{ character, session }, ServiceId::Directory, worker);
		}

		void LogIn(const uint64 character, const WorkerId worker = LocalWorker, const uint64 session = 1)
		{
			Open(character, worker, session);
			Enter(character, worker, session);
			Reach(character, worker, session);
		}

		void LogOut(const uint64 character, const WorkerId worker = LocalWorker, const uint64 session = 1)
		{
			Send(CharacterLeft{ character, session }, ServiceId::Directory, worker);
		}

		/// All members, and two strangers, of whom Emil plays on the other worker.
		void LogInAll()
		{
			LogIn(Anna);
			LogIn(Bert, OtherWorker);
			LogIn(Carl);
			LogIn(Dora);
			LogIn(Emil, OtherWorker);
			Forget();
		}

		/// Fills the group up to four members and invites the two strangers for the fifth place.
		void InviteTwoForLastPlace()
		{
			LogInAll();
			LogIn(6);
			Send(InviteToGroup{ Anna, GetName(6) });
			Send(AcceptGroupInvitation{ 6 });
			Send(InviteToGroup{ Anna, "Dora" });
			Send(InviteToGroup{ Anna, "Emil" });
			Forget();
		}

		void Forget()
		{
			log.clear();
			published.clear();
			database.writes.clear();
		}

		Lines TakeLog() { return std::exchange(log, {}); }
		Lines TakeWrites() { return std::exchange(database.writes, {}); }

		void PassTime(const GameTime duration)
		{
			for (GameTime passed = 0; passed < duration; passed += constants::OneSecond)
			{
				time += constants::OneSecond;
				groups.Update(time);
			}
			Deliver();
		}

		/// Asks for the group of a member with a session that ends right away.
		std::string GetGroup(const uint64 member = Anna)
		{
			const std::string group = Open(member, LocalWorker, 999);
			Send(CloseGroup{ member, 999 });
			return group;
		}
	};

	struct EmptyFixture : GroupFixture
	{
		EmptyFixture() : GroupFixture(std::vector<GroupData>{}) {}
	};

	const std::string NoGroup = "group 0 loot 0/0/0:";
}

TEST_CASE_METHOD(GroupFixture, "A login learns the group of the character", "[groups]")
{
	CHECK(published == Lines{ "7 led by 1: 1 2 3" });
	CHECK(Open(Anna) == "group 7 loot 3/0/2: Anna* Bert Carl");
	CHECK(Open(Dora) == NoGroup);

	Enter(Anna);
	CHECK(TakeLog().empty());
	Reach(Anna);
	CHECK(TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna*@1 Bert Carl" });
}

TEST_CASE_METHOD(GroupFixture, "Every worker with members hears once who is online", "[groups]")
{
	LogIn(Anna);
	LogIn(Carl);
	Open(Bert, OtherWorker);
	Forget();

	// The other worker already has a member who is loading.
	LogOut(Carl);
	CHECK(TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna*@1 Bert Carl", "2: group 7 loot 3/0/2: Anna*@1 Bert Carl" });
	Enter(Bert, OtherWorker);
	Reach(Bert, OtherWorker);
	CHECK(TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna*@1 Bert@2 Carl", "2: group 7 loot 3/0/2: Anna*@1 Bert@2 Carl" });
	LogOut(Bert, OtherWorker);
	CHECK(TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna*@1 Bert Carl" });

	Send(CloseGroup{ Dora, 1 });
	LogOut(Emil);
	CHECK(TakeLog().empty());
}

TEST_CASE_METHOD(GroupFixture, "A login that is given up is forgotten silently", "[groups]")
{
	LogIn(Anna);
	Open(Bert, OtherWorker);
	Forget();
	Send(CloseGroup{ Bert, 1 }, ServiceId::Groups, OtherWorker);
	CHECK(TakeLog().empty());
	LogIn(Carl);
	CHECK(TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna*@1 Bert Carl@1" });
}

TEST_CASE_METHOD(GroupFixture, "A lost worker is forgotten with everybody who was there", "[groups]")
{
	LogIn(Anna);
	LogIn(Bert, OtherWorker);
	Open(Carl, OtherWorker);
	Open(Dora, LocalWorker);
	Forget();

	directory.RemoveWorker(OtherWorker);
	Deliver();
	CHECK(TakeLog().front() == "1: group 7 loot 3/0/2: Anna*@1 Bert Carl");

	// Who was still loading there, too. Otherwise the worker would go on hearing of the group.
	LogOut(Anna);
	LogIn(Anna);
	CHECK(TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna*@1 Bert Carl" });
	LogIn(Carl);
	CHECK(TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna*@1 Bert Carl@1" });
}

TEST_CASE_METHOD(GroupFixture, "The older session of a character ending changes nothing", "[groups]")
{
	LogInAll();
	LogIn(Anna, OtherWorker, 2);
	CHECK(TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna*@2 Bert@2 Carl@1", "2: group 7 loot 3/0/2: Anna*@2 Bert@2 Carl@1" });
	LogOut(Anna);
	CHECK(TakeLog().back() == "2: group 7 loot 3/0/2: Anna*@2 Bert@2 Carl@1");
	PassTime(constants::OneMinute * 2);
	CHECK(TakeLog().empty());
}

TEST_CASE_METHOD(GroupFixture, "A newer login that fails leaves the older session its group", "[groups]")
{
	LogInAll();
	Open(Anna, OtherWorker, 2);
	Send(InviteToGroup{ Anna, "Dora" });
	CHECK(TakeLog().back() == "2: group 7 loot 3/0/2: Anna*@1 Bert@2 Carl@1");
	Send(CloseGroup{ Anna, 2 }, ServiceId::Groups, OtherWorker);
	CHECK(TakeLog().empty());
	Send(LeaveGroup{ Carl });
	CHECK(TakeLog().front() == "1: group 7 loot 3/0/2: Anna*@1 Bert@2");
}

TEST_CASE_METHOD(GroupFixture, "Sessions are told apart by worker and number", "[groups]")
{
	const std::string onFirst = "1: group 7 loot 3/0/2: Anna*@1 Bert Carl";
	Open(Anna);

	SECTION("the same number on another worker")
	{
		Open(Anna, OtherWorker);
		Enter(Anna);
		Reach(Anna);
		CHECK(TakeLog().front() == onFirst);
		Enter(Anna, OtherWorker);
		Reach(Anna, OtherWorker);
		Forget();
		LogOut(Anna, OtherWorker);
		CHECK(TakeLog().front() == onFirst);
	}
	SECTION("another number on the same worker")
	{
		Open(Anna, LocalWorker, 2);
		Enter(Anna);
		Reach(Anna);
		CHECK(TakeLog().front() == onFirst);
		Send(CloseGroup{ Anna, 2 });
		CHECK(TakeLog().empty());
	}
}

TEST_CASE_METHOD(EmptyFixture, "The first invitation founds a group", "[groups]")
{
	LogInAll();
	Send(InviteToGroup{ Anna, "Emil" });
	CHECK(TakeLog() == Lines{ "2: Emil invited by Anna", "1: Anna invite: ok 'Emil'", "1: group 1 loot 3/0/2: Anna*@1" });
	CHECK(TakeWrites() == Lines{ "create 1 1 3 2" });
	CHECK(published == Lines{ "1 led by 1: 1" });

	Forget();
	Send(AcceptGroupInvitation{ Emil }, ServiceId::Groups, OtherWorker);
	CHECK(TakeLog() == Lines{ "1: group 1 loot 3/0/2: Anna*@1 Emil@2", "2: group 1 loot 3/0/2: Anna*@1 Emil@2" });
	CHECK(TakeWrites() == Lines{ "add 1 5" });
	CHECK(published == Lines{ "1 led by 1: 1 5" });

	// Clicked twice.
	Send(AcceptGroupInvitation{ Emil }, ServiceId::Groups, OtherWorker);
	CHECK(TakeLog().empty());
}

TEST_CASE_METHOD(EmptyFixture, "The writes of one group do not wait for those of another", "[groups]")
{
	LogInAll();
	databaseKeys.clear();
	Send(InviteToGroup{ Anna, "Bert" });
	Send(AcceptGroupInvitation{ Bert }, ServiceId::Groups, OtherWorker);
	CHECK(databaseKeys == std::set<uint64>{ 1 });
	Send(InviteToGroup{ Carl, "Dora" });
	CHECK(databaseKeys == std::set<uint64>{ 1, 2 });
}

TEST_CASE_METHOD(GroupFixture, "Who cannot be invited", "[groups]")
{
	LogInAll();
	const auto invite = [this](const uint64 inviter, const String& name)
	{
		Send(InviteToGroup{ inviter, name });
		const Lines lines = TakeLog();
		return lines.size() == 1 ? lines[0].substr(3) : "several";
	};

	CHECK(invite(Anna, "Nobody") == "Anna invite: not found 'Nobody'");
	CHECK(invite(Anna, "dora") == "Anna invite: not found 'dora'");
	CHECK(invite(Anna, "Anna") == "Anna invite: yourself 'Anna'");
	CHECK(invite(Anna, "Bert") == "Anna invite: has group 'Bert'");
	CHECK(invite(Dora, "Anna") == "Dora invite: has group 'Anna'");
	CHECK(invite(Carl, "Dora") == "Carl invite: not leader 'Dora'");

	// Loading: it would not see the invitation.
	Open(6);
	Enter(6);
	CHECK(invite(Anna, "Char6") == "Anna invite: not found 'Char6'");

	Send(InviteToGroup{ Anna, "Dora" });
	Forget();
	CHECK(invite(Anna, "Dora") == "Anna invite: has group 'Dora'");
	CHECK(invite(Emil, "Dora") == "Emil invite: has group 'Dora'");
	CHECK(TakeWrites().empty());
	CHECK(published.empty());
}

TEST_CASE_METHOD(GroupFixture, "Two are invited for the last place", "[groups]")
{
	InviteTwoForLastPlace();
	Send(AcceptGroupInvitation{ Emil }, ServiceId::Groups, OtherWorker);
	CHECK(TakeLog().size() == 2);
	Send(AcceptGroupInvitation{ Dora });
	CHECK(TakeLog() == Lines{ "1: Dora invite: full ''", "1: Anna declined by Dora" });
	CHECK(GetGroup(Dora) == NoGroup);

	// The invitation is over.
	LogIn(8);
	Forget();
	Send(InviteToGroup{ 8, "Dora" });
	CHECK(TakeLog().front() == "1: Dora invited by Char8");
	Send(InviteToGroup{ Anna, "Char8" });
	Forget();
	LogIn(9);
	Forget();
	Send(InviteToGroup{ Anna, "Char9" });
	CHECK(TakeLog() == Lines{ "1: Anna invite: full 'Char9'" });
}

TEST_CASE_METHOD(EmptyFixture, "Declining the only invitation ends the new group silently", "[groups]")
{
	LogInAll();
	Send(InviteToGroup{ Anna, "Dora" });
	Send(InviteToGroup{ Anna, "Emil" });
	Forget();

	Send(DeclineGroupInvitation{ Dora });
	CHECK(TakeLog() == Lines{ "1: Anna declined by Dora" });
	CHECK(TakeWrites().empty());

	Send(DeclineGroupInvitation{ Emil }, ServiceId::Groups, OtherWorker);
	CHECK(TakeLog() == Lines{ "1: Anna declined by Emil", "1: group 1 silently disbanded" });
	CHECK(TakeWrites() == Lines{ "disband 1" });
	CHECK(published == Lines{ "1 led by 0:" });
	CHECK(GetGroup() == NoGroup);

	Send(DeclineGroupInvitation{ Emil }, ServiceId::Groups, OtherWorker);
	CHECK(TakeLog().empty());
}

TEST_CASE_METHOD(GroupFixture, "Declining leaves a group with several members alone", "[groups]")
{
	LogInAll();
	Send(InviteToGroup{ Anna, "Dora" });
	Forget();
	Send(DeclineGroupInvitation{ Dora });
	CHECK(TakeLog() == Lines{ "1: Anna declined by Dora" });
	CHECK(GetGroup() == "group 7 loot 3/0/2: Anna*@1 Bert@2 Carl@1");
}

TEST_CASE_METHOD(GroupFixture, "An invitation ends with the session that shows it", "[groups]")
{
	LogInAll();
	SECTION("logged out")
	{
		Send(InviteToGroup{ Anna, "Dora" });
		Forget();
		LogOut(Dora);
		CHECK(TakeLog() == Lines{ "1: Anna declined by Dora" });
	}
	SECTION("replaced by a newer one")
	{
		Send(InviteToGroup{ Anna, "Dora" });
		LogIn(Dora, OtherWorker, 1);
		Forget();
		LogOut(Dora);
		CHECK(TakeLog() == Lines{ "1: Anna declined by Dora" });
	}
	SECTION("but not with one of the same number on another worker")
	{
		LogIn(Dora, OtherWorker);
		Send(InviteToGroup{ Anna, "Dora" });
		Forget();
		LogOut(Dora);
		CHECK(TakeLog().empty());
	}
	SECTION("but not with an older one")
	{
		LogIn(Dora, LocalWorker, 2);
		Send(InviteToGroup{ Anna, "Dora" });
		LogOut(Dora, LocalWorker, 1);
		Forget();
		Send(AcceptGroupInvitation{ Dora });
		CHECK(TakeLog().front() == "1: group 7 loot 3/0/2: Anna*@1 Bert@2 Carl@1 Dora@1");
	}
}

TEST_CASE_METHOD(EmptyFixture, "Who founds a group gives up the own invitation", "[groups]")
{
	LogInAll();
	Send(InviteToGroup{ Anna, "Dora" });
	Forget();
	Send(InviteToGroup{ Dora, "Emil" });
	CHECK(TakeLog() == Lines{ "1: Anna declined by Dora", "1: group 1 silently disbanded", "2: Emil invited by Dora", "1: Dora invite: ok 'Emil'", "1: group 2 loot 3/0/2: Dora*@1" });
}

TEST_CASE_METHOD(EmptyFixture, "Whoever went offline while a name is looked up invites nobody", "[groups]")
{
	LogInAll();
	SECTION("altogether")
	{
	}
	SECTION("and is loading again")
	{
		Open(Anna, OtherWorker, 2);
	}
	bus.Send(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Groups), InviteToGroup{ Anna, "Dora" });
	bus.Send(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Groups), CloseGroup{ Anna, 1 });
	Deliver();
	CHECK(TakeLog().empty());
	CHECK(TakeWrites().empty());
}

TEST_CASE_METHOD(GroupFixture, "An invitation to a group that ended cannot be accepted", "[groups]")
{
	LogInAll();
	Send(InviteToGroup{ Anna, "Dora" });
	Send(DisbandGroup{ Anna });
	Forget();
	Send(AcceptGroupInvitation{ Dora });
	CHECK(TakeLog() == Lines{ "1: Dora invite: no group ''" });
	CHECK(TakeWrites().empty());
}

TEST_CASE_METHOD(GroupFixture, "Removing somebody", "[groups]")
{
	LogInAll();
	SECTION("is refused")
	{
		Send(RemoveFromGroup{ Dora, "Bert" });
		Send(RemoveFromGroup{ Carl, "Bert" });
		Send(RemoveFromGroup{ Anna, "Dora" });
		CHECK(TakeLog() == Lines{ "1: Dora leave: no group 'Bert'", "1: Carl leave: not leader 'Bert'", "1: Anna leave: not in party 'Dora'" });
		CHECK(TakeWrites().empty());
	}
	SECTION("is told to the worker that has no other member")
	{
		Send(RemoveFromGroup{ Anna, "Bert" });
		CHECK(TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna*@1 Carl@1", "2: group 7 loot 3/0/2: Anna*@1 Carl@1" });
		CHECK(TakeWrites() == Lines{ "remove 7 2" });
		CHECK(published == Lines{ "7 led by 1: 1 3" });
		CHECK(GetGroup(Bert) == NoGroup);

		Send(LeaveGroup{ Anna });
		CHECK(TakeLog() == Lines{ "1: group 7 disbanded" });
	}
}

TEST_CASE_METHOD(GroupFixture, "Leaving", "[groups]")
{
	LogInAll();
	SECTION("without a group")
	{
		Send(LeaveGroup{ Dora });
		CHECK(TakeLog() == Lines{ "1: Dora leave: no group ''" });
	}
	SECTION("the leader and loot master is followed")
	{
		Send(SetGroupLoot{ Anna, loot_method::MasterLoot, 0, 3 });
		Forget();
		Send(LeaveGroup{ Anna });
		CHECK(TakeLog() == Lines{ "1: group 7 loot 2/2/3: Bert*@2 Carl@1", "2: group 7 loot 2/2/3: Bert*@2 Carl@1" });
		CHECK(TakeWrites() == Lines{ "remove 7 1", "leader 7 2", "loot 7 2 2 3" });
		CHECK(published == Lines{ "7 led by 2: 2 3" });
	}
	SECTION("the leader is followed by somebody who is there")
	{
		Send(SetGroupLoot{ Anna, loot_method::MasterLoot, 0, 3 });
		LogOut(Bert, OtherWorker);
		Forget();
		Send(LeaveGroup{ Anna });
		CHECK(TakeLog() == Lines{ "1: group 7 loot 2/3/3: Bert Carl*@1" });
		CHECK(TakeWrites() == Lines{ "remove 7 1", "leader 7 3", "loot 7 2 3 3" });
	}
	SECTION("the last but one ends the group")
	{
		Send(LeaveGroup{ Carl });
		CHECK(TakeWrites() == Lines{ "remove 7 3" });
		Forget();
		Send(LeaveGroup{ Bert }, ServiceId::Groups, OtherWorker);
		CHECK(TakeLog() == Lines{ "1: group 7 disbanded", "2: group 7 disbanded" });
		CHECK(TakeWrites() == Lines{ "disband 7" });
		CHECK(published == Lines{ "7 led by 0:" });
		CHECK(GetGroup() == NoGroup);
	}
}

TEST_CASE_METHOD(GroupFixture, "Disbanding", "[groups]")
{
	LogInAll();
	Send(DisbandGroup{ Dora });
	Send(DisbandGroup{ Carl });
	CHECK(TakeLog() == Lines{ "1: Dora disband: no group ''", "1: Carl disband: not leader ''" });
	Send(DisbandGroup{ Anna });
	CHECK(TakeLog() == Lines{ "1: group 7 disbanded", "2: group 7 disbanded" });
	CHECK(TakeWrites() == Lines{ "disband 7" });
}

TEST_CASE_METHOD(GroupFixture, "Only the leader changes the loot rules", "[groups]")
{
	LogInAll();
	Send(SetGroupLoot{ Carl, loot_method::RoundRobin, 0, 2 });
	Send(SetGroupLoot{ Dora, loot_method::RoundRobin, 0, 2 });
	Send(SetGroupLoot{ Anna, 4, 0, 2 });
	CHECK(TakeLog().empty());
	CHECK(TakeWrites().empty());

	Send(SetGroupLoot{ Anna, loot_method::MasterLoot, Bert, 4 });
	CHECK(TakeLog() == Lines{ "1: group 7 loot 2/2/4: Anna*@1 Bert@2 Carl@1", "2: group 7 loot 2/2/4: Anna*@1 Bert@2 Carl@1" });
	CHECK(TakeWrites() == Lines{ "loot 7 2 2 4" });
	CHECK(published.empty());
}

TEST_CASE_METHOD(GroupFixture, "A group waits a minute for its leader", "[groups]")
{
	LogIn(Anna);
	LogIn(Carl);
	Forget();
	LogOut(Anna);
	CHECK(TakeLog().size() == 1);
	PassTime(constants::OneSecond * 59);
	CHECK(TakeLog().empty());

	SECTION("then somebody who is there leads it")
	{
		PassTime(constants::OneSecond);
		CHECK(TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna Bert Carl*@1" });
		CHECK(TakeWrites() == Lines{ "leader 7 3" });
		CHECK(published == Lines{ "7 led by 3: 1 2 3" });
		PassTime(constants::OneMinute * 2);
		CHECK(TakeLog().empty());
	}
	SECTION("the loot master goes along")
	{
		LogIn(Anna);
		Send(SetGroupLoot{ Anna, loot_method::MasterLoot, 0, 3 });
		LogOut(Anna);
		Forget();
		PassTime(constants::OneMinute);
		CHECK(TakeLog() == Lines{ "1: group 7 loot 2/3/3: Anna Bert Carl*@1" });
		CHECK(TakeWrites() == Lines{ "leader 7 3", "loot 7 2 3 3" });
	}
	SECTION("a member who comes or goes does not start it again")
	{
		LogIn(Bert, OtherWorker);
		Forget();
		PassTime(constants::OneSecond);
		CHECK(TakeWrites() == Lines{ "leader 7 2" });
	}
	SECTION("the leader comes back")
	{
		LogIn(Anna);
		Forget();
		PassTime(constants::OneMinute);
		CHECK(TakeWrites().empty());
		LogOut(Anna);
		PassTime(constants::OneSecond * 59);
		CHECK(TakeWrites().empty());
	}
	SECTION("nobody is there")
	{
		LogOut(Carl);
		PassTime(constants::OneMinute * 5);
		LogIn(Bert, OtherWorker);
		PassTime(constants::OneSecond * 59);
		CHECK(TakeWrites().empty());
		PassTime(constants::OneSecond);
		CHECK(TakeWrites() == Lines{ "leader 7 2" });
	}
	SECTION("the group ends")
	{
		LogIn(Bert, OtherWorker);
		Send(LeaveGroup{ Bert }, ServiceId::Groups, OtherWorker);
		Send(LeaveGroup{ Carl });
		Forget();
		PassTime(constants::OneMinute);
		CHECK(TakeWrites().empty());
	}
}

TEST_CASE_METHOD(GroupFixture, "Deleted characters leave their group", "[groups]")
{
	SECTION("a member, with nobody online")
	{
		Send(DeleteCharacter{ Bert }, ServiceId::Directory);
		CHECK(TakeWrites() == Lines{ "remove 7 2" });
		CHECK(GetGroup() == "group 7 loot 3/0/2: Anna* Carl");
	}
	SECTION("the leader takes the group along")
	{
		LogIn(Bert, OtherWorker);
		Forget();
		Send(DeleteCharacter{ Anna }, ServiceId::Directory);
		CHECK(TakeWrites() == Lines{ "disband 7" });
		CHECK(TakeLog() == Lines{ "2: group 7 disbanded" });
	}
	SECTION("somebody invited")
	{
		LogInAll();
		Send(InviteToGroup{ Anna, "Dora" });
		Forget();
		Send(DeleteCharacter{ Dora }, ServiceId::Directory);
		CHECK(TakeLog() == Lines{ "1: Anna declined by Dora" });
	}
}

TEST_CASE_METHOD(GroupFixture, "A write that fails takes nothing back", "[groups]")
{
	LogInAll();
	database.writeFails = true;
	Send(LeaveGroup{ Carl });
	CHECK(GetGroup() == "group 7 loot 3/0/2: Anna*@1 Bert@2");
}

TEST_CASE("Groups are repaired when they are loaded", "[groups]")
{
	SECTION("a character in two groups stays in the one it leads")
	{
		GroupFixture f{ { MakeData(3, Anna, { Anna, Bert, Carl }), MakeData(4, Bert, { Bert, Carl, Dora, Emil }) } };
		CHECK(f.published == Lines{ "3 led by 1: 1 3", "4 led by 2: 2 4 5" });
		CHECK(f.TakeWrites() == Lines{ "remove 3 2", "remove 4 3" });
	}
	SECTION("or in the first one")
	{
		GroupFixture f{ { MakeData(3, Anna, { Anna, Carl }), MakeData(4, Bert, { Bert, Carl, Dora }) } };
		CHECK(f.published == Lines{ "3 led by 1: 1 3", "4 led by 2: 2 4" });
		CHECK(f.TakeWrites() == Lines{ "remove 4 3" });
	}
	SECTION("the leader is no member")
	{
		GroupFixture f{ { MakeData(3, 99, { Carl, Bert }) } };
		CHECK(f.published == Lines{ "3 led by 2: 2 3" });
		CHECK(f.TakeWrites() == Lines{ "leader 3 2" });
	}
	SECTION("somebody leads a group it left")
	{
		GroupFixture f{ { MakeData(3, Anna, { Bert, Carl }), MakeData(4, Dora, { Dora, Anna }) } };
		CHECK(f.published == Lines{ "3 led by 2: 2 3", "4 led by 4: 1 4" });
		CHECK(f.TakeWrites() == Lines{ "leader 3 2" });
	}
	SECTION("too many members, or one twice")
	{
		GroupFixture f{ { MakeData(3, Anna, { Anna, Bert, Bert, Carl, Dora, Emil, 6 }) } };
		CHECK(f.published == Lines{ "3 led by 1: 1 2 3 4 5" });
		CHECK(f.TakeWrites() == Lines{ "remove 3 2", "remove 3 6" });
	}
	SECTION("nobody joined")
	{
		GroupFixture f{ { MakeData(3, Anna, { Anna }), MakeData(8, Bert, {}) } };
		CHECK(f.published.empty());
		CHECK(f.TakeWrites() == Lines{ "disband 3", "disband 8" });

		// Their ids are not used again.
		f.LogInAll();
		f.Send(InviteToGroup{ Anna, "Dora" });
		CHECK(f.TakeWrites() == Lines{ "create 9 1 3 2" });
	}
	SECTION("loot rules")
	{
		GroupData good = MakeData(3, Anna, { Anna, Bert });
		good.lootMethod = loot_method::MasterLoot;
		good.lootMaster = Bert;
		good.lootThreshold = 4;
		GroupData bad = MakeData(4, Carl, { Carl, Dora });
		bad.lootMethod = 9;
		GroupFixture f{ { good, bad } };
		CHECK(f.GetGroup(Anna) == "group 3 loot 2/2/4: Anna* Bert");
		CHECK(f.GetGroup(Carl) == "group 4 loot 3/0/2: Carl* Dora");
	}
}

TEST_CASE("The realm does not start without its groups", "[groups]")
{
	GroupFixture f;
	CHECK(f.groups.IsLoaded());
	f.database.groups.reset();
	f.groups.Load();
	CHECK_THROWS_AS(f.Deliver(), std::runtime_error);
}

TEST_CASE("A renamed member has the new name in the group", "[group]")
{
	GroupFixture f;
	f.LogIn(Anna);
	f.LogIn(Bert, OtherWorker);
	f.Forget();

	f.Send(RenameCharacter{ Carl, "Cord" }, ServiceId::Directory);
	CHECK(f.TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna*@1 Bert@2 Cord", "2: group 7 loot 3/0/2: Anna*@1 Bert@2 Cord" });

	f.Send(RemoveFromGroup{ Anna, "Cord" });
	CHECK(f.TakeWrites() == Lines{ "remove 7 3" });
}

TEST_CASE("A new hub shows each group once, with who is online", "[groups]")
{
	GroupFixture f;
	f.Send(CharactersReturned{ { { Anna, 1, { "Anna", 1, 1, 1 }, true }, { Dora, 1, { "Dora", 1, 1, 1 }, true } } }, ServiceId::Directory);
	f.Send(CharactersReturned{ { { Bert, 1, { "Bert", 1, 1, 1 }, true } } }, ServiceId::Directory, OtherWorker);
	CHECK(f.TakeLog().empty());

	f.groups.OnServicesOpen(f.time);
	f.Deliver();
	const std::string group = "group 7 loot 3/0/2: Anna*@1 Bert@2 Carl";
	CHECK(f.TakeLog() == Lines{ "1: " + group, "2: " + group });

	f.LogOut(Bert, OtherWorker);
	CHECK(f.TakeLog() == Lines{ "1: group 7 loot 3/0/2: Anna*@1 Bert Carl" });
}

TEST_CASE("A leader who did not return is away since the services opened", "[groups]")
{
	GroupFixture f;
	f.time += constants::OneHour;
	f.Send(CharactersReturned{ { { Bert, 1, { "Bert", 1, 1, 1 }, true } } }, ServiceId::Directory);
	f.groups.OnServicesOpen(f.time);
	f.Deliver();

	f.PassTime(GroupService::LeaderAwayLimit - constants::OneSecond);
	CHECK(f.TakeWrites().empty());
	f.PassTime(constants::OneSecond);
	CHECK(f.TakeWrites() == Lines{ "leader 7 2" });
}

TEST_CASE("A worker hears of group changes that the last hub did not store", "[groups]")
{
	GroupFixture f;
	f.Send(CharactersReturned{ { { Dora, 1, { "Dora", 1, 1, 1 }, true }, { Emil, 1, { "Emil", 1, 1, 1 }, true } } }, ServiceId::Directory);

	// Dora is not in this group, and the other one does not exist.
	f.Send(GroupReturned{ Party });
	f.Send(GroupReturned{ 99 });
	f.groups.OnServicesOpen(f.time);
	f.Deliver();
	Lines log = f.TakeLog();
	std::ranges::sort(log);
	CHECK(log == Lines{ "1: group 7 loot 3/0/2: Anna* Bert Carl", "1: group 99 disbanded" });

	f.groups.OnServicesOpen(f.time);
	f.Deliver();
	CHECK(f.TakeLog().empty());
}
