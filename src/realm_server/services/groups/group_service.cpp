// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "group_service.h"

#include "base/clock.h"
#include "base/utilities.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <ranges>
#include <stdexcept>

namespace mmo
{
	namespace
	{
		constexpr Endpoint Self = Endpoint::Service(ServiceId::Groups);
	}

	GroupService::GroupService(MessageBus& bus, AsyncGroupDatabase& database)
		: m_bus(bus)
		, m_database(database)
	{
		bus.Answer<OpenGroup>(Self, [this](const Endpoint sender, const OpenGroup& request, const std::function<void(GroupRoster)>& answer) { answer(OnOpen(sender.GetWorker(), request)); });
		bus.Handle<CloseGroup>(Self, [this](const Endpoint sender, const CloseGroup& message) { OnSessionEnded(message.character, sender.GetWorker(), message.session); });
		bus.Handle<GroupReturned>(Self, [this](const Endpoint sender, const GroupReturned& message) { m_returnedGroups[message.group].insert(sender.GetWorker()); });
		bus.Handle<InviteToGroup>(Self, [this](Endpoint, const InviteToGroup& message) { OnInvite(message); });
		bus.Handle<AcceptGroupInvitation>(Self, [this](Endpoint, const AcceptGroupInvitation& message) { OnAccept(message.character); });
		bus.Handle<DeclineGroupInvitation>(Self, [this](Endpoint, const DeclineGroupInvitation& message) { EndInvitation(message.character); });
		bus.Handle<RemoveFromGroup>(Self, [this](Endpoint, const RemoveFromGroup& message) { OnRemove(message); });
		bus.Handle<LeaveGroup>(Self, [this](Endpoint, const LeaveGroup& message) { OnLeave(message.character); });
		bus.Handle<DisbandGroup>(Self, [this](Endpoint, const DisbandGroup& message) { OnDisband(message.character); });
		bus.Handle<SetGroupLoot>(Self, [this](Endpoint, const SetGroupLoot& message) { OnSetLoot(message); });

		bus.Subscribe<CharacterOnline>(Self, [this](const CharacterOnline& event) { OnOnline(event); });
		bus.Subscribe<CharacterInWorld>(Self, [this](const CharacterInWorld& event) { OnInWorld(event); });
		bus.Subscribe<CharacterOffline>(Self, [this](const CharacterOffline& event) { OnSessionEnded(event.character, event.worker, event.session); });
		bus.Subscribe<WorkerGone>(Self, [this](const WorkerGone& event) { OnWorkerGone(event.worker); });
		bus.Subscribe<CharacterRenamed>(Self, [this](const CharacterRenamed& event) { OnRenamed(event); });
		bus.Subscribe<CharacterDeleted>(Self, [this](const CharacterDeleted& event) { OnDeleted(event.character); });
	}

	void GroupService::Load()
	{
		ILOG("Loading groups...");
		const auto loaded = [this, startTime = GetAsyncTimeMs()](const std::optional<std::vector<GroupData>>& groups)
		{
			if (!groups)
			{
				ELOG("Failed to load groups!");
				throw std::runtime_error("Failed to load groups!");
			}

			OnLoaded(*groups);
			ILOG("Loaded " << m_groups.size() << " groups in " << (GetAsyncTimeMs() - startTime) << " ms");
			m_isLoaded = true;
		};
		m_database.asyncRequestKeyedOrFail(database_key::Global, loaded, [loaded]() { loaded(std::nullopt); }, &IGroupDatabase::LoadGroups);
	}

	void GroupService::OnServicesOpen(const GameTime now)
	{
		m_now = now;
		for (const auto& [id, group] : m_groups)
		{
			const auto returned = m_returnedGroups.find(id);
			ShowGroup(group, returned != m_returnedGroups.end() ? returned->second : std::set<WorkerId>());
		}

		for (const auto& [id, workers] : std::exchange(m_returnedGroups, {}))
		{
			if (m_groups.contains(id))
			{
				continue;
			}
			WLOG("Group " << id << " was not stored by the last hub and is gone");
			for (const WorkerId worker : workers)
			{
				m_bus.Send(Self, Endpoint::Worker(worker), GroupDisbanded{ id });
			}
		}
	}

	void GroupService::Update(const GameTime now)
	{
		m_now = now;

		std::vector<uint64> overdue;
		for (const auto& [groupId, since] : m_leaderAway)
		{
			if (now >= since + LeaderAwayLimit)
			{
				overdue.push_back(groupId);
			}
		}

		for (const uint64 groupId : overdue)
		{
			Group& group = m_groups.at(groupId);
			const uint64 leader = group.GetLeader();
			const GroupLoot loot = group.GetLoot();
			HandOver(group, FindFollower(group));
			StoreLeadership(group, leader, loot);
			PublishGroup(group);
			ShowGroup(group);
		}
	}

	GroupRoster GroupService::OnOpen(const WorkerId worker, const OpenGroup& request)
	{
		m_characters[request.character].sessions.push_back({ worker, request.session, false });

		const Group* const group = FindGroupOf(request.character);
		return group ? MakeRoster(*group) : GroupRoster();
	}

	void GroupService::OnInvite(const InviteToGroup& message)
	{
		m_bus.Request(Self, Endpoint::Service(ServiceId::Directory), FindCharacter{ message.name },
			[this, inviter = message.character, name = message.name](const std::optional<CharacterFound>& found) { OnFoundForInvitation(inviter, name, found); });
	}

	void GroupService::OnFoundForInvitation(const uint64 inviter, const String& name, const std::optional<CharacterFound>& found)
	{
		// The inviter may have gone offline meanwhile.
		if (!IsOnline(inviter))
		{
			return;
		}

		// Whoever is still loading could not see the invitation.
		if (!found || !found->isOnline || !IsOnline(found->character))
		{
			SendResult(inviter, party_operation::Invite, party_result::CantFindTarget, name);
			return;
		}

		const uint64 invited = found->character;
		if (invited == inviter)
		{
			SendResult(inviter, party_operation::Invite, party_result::CantInviteYourself, name);
			return;
		}

		if (m_groupOf.contains(invited) || m_invitations.contains(invited))
		{
			SendResult(inviter, party_operation::Invite, party_result::AlreadyInGroup, name);
			return;
		}

		Group* group = FindGroupOf(inviter);
		if (!group)
		{
			// Whoever founds a group does not join another one.
			EndInvitation(inviter);

			group = &AddGroup(Group{ m_groupIds.GenerateId(), inviter, m_characters.at(inviter).name });
			Store(group->GetId(), &IGroupDatabase::CreateGroup, group->GetId(), inviter, static_cast<uint8>(group->GetLoot().method), group->GetLoot().threshold);
			PublishGroup(*group);
		}
		else if (group->GetLeader() != inviter)
		{
			SendResult(inviter, party_operation::Invite, party_result::YouNotLeader, name);
			return;
		}
		else if (group->IsFull())
		{
			SendResult(inviter, party_operation::Invite, party_result::PartyFull, name);
			return;
		}

		const Session& session = *FindSession(invited);
		m_invitations[invited] = Invitation{ group->GetId(), inviter, name, session.worker, session.id };
		SendTo(invited, GroupInvitation{ invited, m_characters.at(inviter).name });
		SendResult(inviter, party_operation::Invite, party_result::Ok, name);
		ShowGroup(*group);
	}

	void GroupService::OnAccept(const uint64 character)
	{
		const auto it = m_invitations.find(character);
		if (it == m_invitations.end())
		{
			// Accepted twice, or too late.
			if (!m_groupOf.contains(character))
			{
				SendResult(character, party_operation::Invite, party_result::YouNotInGroup);
			}
			return;
		}

		const Invitation invitation = std::move(it->second);
		m_invitations.erase(it);

		Group& group = m_groups.at(invitation.group);
		if (!group.Add(character, invitation.name))
		{
			SendResult(character, party_operation::Invite, party_result::PartyFull);
			SendTo(invitation.inviter, GroupInvitationDeclined{ invitation.inviter, invitation.name });
			return;
		}

		m_groupOf[character] = invitation.group;
		Store(invitation.group, &IGroupDatabase::AddGroupMember, invitation.group, character);
		PublishGroup(group);
		ShowGroup(group);
	}

	void GroupService::OnRemove(const RemoveFromGroup& message)
	{
		Group* const group = FindGroupOf(message.character);
		if (!group)
		{
			SendResult(message.character, party_operation::Leave, party_result::YouNotInGroup, message.name);
			return;
		}

		if (group->GetLeader() != message.character)
		{
			SendResult(message.character, party_operation::Leave, party_result::YouNotLeader, message.name);
			return;
		}

		const uint64 removed = group->FindMember(message.name);
		if (removed == 0)
		{
			SendResult(message.character, party_operation::Leave, party_result::NotInYourParty, message.name);
			return;
		}

		RemoveMember(*group, removed);
	}

	void GroupService::OnLeave(const uint64 character)
	{
		if (Group* const group = FindGroupOf(character))
		{
			RemoveMember(*group, character);
			return;
		}

		SendResult(character, party_operation::Leave, party_result::YouNotInGroup);
	}

	void GroupService::OnDisband(const uint64 character)
	{
		const Group* const group = FindGroupOf(character);
		if (!group || group->GetLeader() != character)
		{
			SendResult(character, party_operation::Disband, group ? party_result::YouNotLeader : party_result::YouNotInGroup);
			return;
		}

		Disband(group->GetId(), false);
	}

	void GroupService::OnSetLoot(const SetGroupLoot& message)
	{
		Group* const group = FindGroupOf(message.character);
		if (!group || group->GetLeader() != message.character)
		{
			return;
		}

		if (!group->SetLoot({ static_cast<LootMethod>(message.method), message.master, message.threshold }))
		{
			WLOG("Character " << log_hex_digit(message.character) << " wants an invalid loot method " << static_cast<uint32>(message.method) << " / threshold " << static_cast<uint32>(message.threshold));
			return;
		}

		const GroupLoot& loot = group->GetLoot();
		Store(group->GetId(), &IGroupDatabase::SetGroupLootMethod, group->GetId(), static_cast<uint8>(loot.method), loot.master, loot.threshold);
		ShowGroup(*group);
	}

	void GroupService::OnOnline(const CharacterOnline& event)
	{
		if (event.isReturning)
		{
			m_characters[event.character].sessions.push_back({ event.worker, event.session, false });
		}
		if (const auto it = m_characters.find(event.character); it != m_characters.end())
		{
			it->second.name = event.profile.name;
		}
	}

	void GroupService::OnInWorld(const CharacterInWorld& event)
	{
		const auto it = m_characters.find(event.character);
		if (it == m_characters.end())
		{
			return;
		}

		for (Session& session : it->second.sessions)
		{
			if (session.worker == event.worker && session.id == event.session)
			{
				session.isInWorld = true;
			}
		}

		if (const Group* const group = FindGroupOf(event.character); group && !event.isReturning)
		{
			ShowGroup(*group);
		}
	}

	void GroupService::OnSessionEnded(const uint64 character, const WorkerId worker, const uint64 session)
	{
		const auto it = m_characters.find(character);
		if (it == m_characters.end())
		{
			return;
		}

		std::vector<Session>& sessions = it->second.sessions;
		const auto ended = std::ranges::find_if(sessions, [worker, session](const Session& entry) { return entry.worker == worker && entry.id == session; });
		if (ended == sessions.end())
		{
			return;
		}

		const bool wasInWorld = ended->isInWorld;
		sessions.erase(ended);
		if (sessions.empty())
		{
			m_characters.erase(it);
		}

		// Another session does not show the invitation.
		if (const auto invitation = m_invitations.find(character);
			invitation != m_invitations.end() && invitation->second.worker == worker && invitation->second.session == session)
		{
			EndInvitation(character);
		}

		if (const Group* const group = FindGroupOf(character); group && wasInWorld)
		{
			ShowGroup(*group);
		}
	}

	void GroupService::OnWorkerGone(const WorkerId worker)
	{
		std::vector<std::pair<uint64, uint64>> ended;
		for (const auto& [id, character] : m_characters)
		{
			for (const Session& session : character.sessions)
			{
				if (session.worker == worker)
				{
					ended.emplace_back(id, session.id);
				}
			}
		}

		for (const auto& [character, session] : ended)
		{
			OnSessionEnded(character, worker, session);
		}
	}

	void GroupService::OnRenamed(const CharacterRenamed& event)
	{
		if (Group* const group = FindGroupOf(event.character))
		{
			group->SetName(event.character, event.name);
			ShowGroup(*group);
		}
	}

	void GroupService::OnDeleted(const uint64 character)
	{
		EndInvitation(character);

		Group* const group = FindGroupOf(character);
		if (group && group->GetLeader() == character)
		{
			Disband(group->GetId(), false);
		}
		else if (group)
		{
			RemoveMember(*group, character);
		}
	}

	void GroupService::OnLoaded(const std::vector<GroupData>& groups)
	{
		std::unordered_map<uint64, uint64> groupOfLeader;
		for (const GroupData& data : groups)
		{
			// Who left a group does not lead it, even if its follower could not be stored.
			if (std::ranges::any_of(data.members, [&data](const GroupMemberData& member) { return member.guid == data.leaderGuid; }))
			{
				groupOfLeader.emplace(data.leaderGuid, data.id);
			}
			m_groupIds.NotifyId(data.id);
		}

		for (const GroupData& data : groups)
		{
			// A write that failed can leave a character in two groups. It stays in the one it leads, else in the
			// first one.
			std::map<uint64, String> members;
			for (const GroupMemberData& member : data.members)
			{
				const auto led = groupOfLeader.find(member.guid);
				const bool isElsewhere = led != groupOfLeader.end() ? led->second != data.id : m_groupOf.contains(member.guid);
				if (isElsewhere || members.size() >= Group::MaxMembers || !members.emplace(member.guid, member.name).second)
				{
					ELOG("Character " << log_hex_digit(member.guid) << " is stored in group " << data.id << " without a place there: removed from it");
					Store(data.id, &IGroupDatabase::RemoveGroupMember, data.id, member.guid);
				}
			}

			// The realm stopped while the first invitation was open.
			if (members.size() < 2)
			{
				ILOG("Group " << data.id << " has nobody to play with and is disbanded");
				Store(data.id, &IGroupDatabase::DisbandGroup, data.id);
				continue;
			}

			const auto leader = members.contains(data.leaderGuid) ? members.find(data.leaderGuid) : members.begin();
			Group group{ data.id, leader->first, leader->second };
			for (const auto& [character, name] : members)
			{
				group.Add(character, name);
			}
			if (leader->first != data.leaderGuid)
			{
				ELOG("Group " << data.id << " was led by somebody who is no member");
				Store(data.id, &IGroupDatabase::SetGroupLeader, data.id, leader->first);
			}
			if (!group.SetLoot({ static_cast<LootMethod>(data.lootMethod), data.lootMaster, data.lootThreshold }))
			{
				ELOG("Group " << data.id << " has invalid loot rules and gets the usual ones");
			}
			PublishGroup(AddGroup(std::move(group)));
		}
	}

	void GroupService::EndInvitation(const uint64 character)
	{
		const auto it = m_invitations.find(character);
		if (it == m_invitations.end())
		{
			return;
		}

		const Invitation invitation = std::move(it->second);
		m_invitations.erase(it);
		SendTo(invitation.inviter, GroupInvitationDeclined{ invitation.inviter, invitation.name });

		const bool isWaiting = std::ranges::any_of(m_invitations, [&invitation](const auto& entry) { return entry.second.group == invitation.group; });
		if (!isWaiting && m_groups.at(invitation.group).GetMembers().size() < 2)
		{
			Disband(invitation.group, true);
		}
	}

	Group& GroupService::AddGroup(Group group)
	{
		for (const uint64 member : std::views::keys(group.GetMembers()))
		{
			m_groupOf[member] = group.GetId();
		}

		const uint64 id = group.GetId();
		return m_groups.emplace(id, std::move(group)).first->second;
	}

	void GroupService::RemoveMember(Group& group, const uint64 character)
	{
		if (group.GetMembers().size() <= 2)
		{
			Disband(group.GetId(), false);
			return;
		}

		const uint64 groupId = group.GetId();
		const uint64 leader = group.GetLeader();
		const GroupLoot loot = group.GetLoot();
		group.Remove(character);
		m_groupOf.erase(character);

		// A follower who is away could do nothing for the group.
		if (const uint64 follower = FindFollower(group); group.GetLeader() != leader && follower != 0)
		{
			HandOver(group, follower);
		}

		Store(groupId, &IGroupDatabase::RemoveGroupMember, groupId, character);
		StoreLeadership(group, leader, loot);

		PublishGroup(group);
		ShowGroup(group, GetWorkers(character));
	}

	void GroupService::Disband(const uint64 groupId, const bool isSilent)
	{
		const Group& group = m_groups.at(groupId);
		for (const WorkerId worker : GetWorkers(group))
		{
			m_bus.Send(Self, Endpoint::Worker(worker), GroupDisbanded{ groupId, static_cast<uint8>(isSilent) });
		}

		for (const uint64 member : std::views::keys(group.GetMembers()))
		{
			m_groupOf.erase(member);
		}
		std::erase_if(m_invitations, [groupId](const auto& entry) { return entry.second.group == groupId; });
		m_leaderAway.erase(groupId);
		m_groups.erase(groupId);

		Store(groupId, &IGroupDatabase::DisbandGroup, groupId);
		m_bus.Publish(Self, GroupChanged{ groupId });
	}

	uint64 GroupService::FindFollower(const Group& group) const
	{
		const auto members = std::views::keys(group.GetMembers());
		const auto follower = std::ranges::find_if(members, [this](const uint64 member) { return IsOnline(member); });
		return follower != members.end() ? *follower : 0;
	}

	void GroupService::HandOver(Group& group, const uint64 character)
	{
		GroupLoot loot = group.GetLoot();
		if (loot.master == group.GetLeader())
		{
			loot.master = character;
			group.SetLoot(loot);
		}
		group.SetLeader(character);
	}

	void GroupService::StoreLeadership(const Group& group, const uint64 previousLeader, const GroupLoot& previousLoot)
	{
		if (group.GetLeader() != previousLeader)
		{
			Store(group.GetId(), &IGroupDatabase::SetGroupLeader, group.GetId(), group.GetLeader());
		}
		if (const GroupLoot& loot = group.GetLoot(); loot != previousLoot)
		{
			Store(group.GetId(), &IGroupDatabase::SetGroupLootMethod, group.GetId(), static_cast<uint8>(loot.method), loot.master, loot.threshold);
		}
	}

	Group* GroupService::FindGroupOf(const uint64 character)
	{
		const auto it = m_groupOf.find(character);
		return it != m_groupOf.end() ? &m_groups.at(it->second) : nullptr;
	}

	const GroupService::Session* GroupService::FindSession(const uint64 character) const
	{
		const auto it = m_characters.find(character);
		if (it == m_characters.end())
		{
			return nullptr;
		}

		const std::vector<Session>& sessions = it->second.sessions;
		const auto inWorld = std::find_if(sessions.rbegin(), sessions.rend(), [](const Session& session) { return session.isInWorld; });
		return inWorld != sessions.rend() ? &*inWorld : &sessions.back();
	}

	bool GroupService::IsOnline(const uint64 character) const
	{
		const Session* const session = FindSession(character);
		return session && session->isInWorld;
	}

	std::set<WorkerId> GroupService::GetWorkers(const Group& group) const
	{
		std::set<WorkerId> workers;
		for (const uint64 member : std::views::keys(group.GetMembers()))
		{
			workers.merge(GetWorkers(member));
		}
		return workers;
	}

	std::set<WorkerId> GroupService::GetWorkers(const uint64 character) const
	{
		std::set<WorkerId> workers;
		if (const auto it = m_characters.find(character); it != m_characters.end())
		{
			for (const Session& session : it->second.sessions)
			{
				workers.insert(session.worker);
			}
		}
		return workers;
	}

	GroupRoster GroupService::MakeRoster(const Group& group) const
	{
		GroupRoster roster;
		roster.group = group.GetId();
		roster.leader = group.GetLeader();
		roster.lootMethod = static_cast<uint8>(group.GetLoot().method);
		roster.lootMaster = group.GetLoot().master;
		roster.lootThreshold = group.GetLoot().threshold;
		for (const auto& [character, name] : group.GetMembers())
		{
			const Session* const session = FindSession(character);
			const bool isOnline = session && session->isInWorld;
			roster.members.push_back({ character, name, static_cast<uint8>(isOnline), isOnline ? session->worker : WorkerId(0) });
		}
		return roster;
	}

	void GroupService::ShowGroup(const Group& group, std::set<WorkerId> moreWorkers)
	{
		WatchLeader(group);

		moreWorkers.merge(GetWorkers(group));
		const GroupRoster roster = MakeRoster(group);
		for (const WorkerId worker : moreWorkers)
		{
			m_bus.Send(Self, Endpoint::Worker(worker), roster);
		}
	}

	void GroupService::WatchLeader(const Group& group)
	{
		const bool isAnybodyOnline = std::ranges::any_of(std::views::keys(group.GetMembers()), [this](const uint64 member) { return IsOnline(member); });
		if (isAnybodyOnline && !IsOnline(group.GetLeader()))
		{
			m_leaderAway.try_emplace(group.GetId(), m_now);
		}
		else
		{
			m_leaderAway.erase(group.GetId());
		}
	}

	void GroupService::PublishGroup(const Group& group)
	{
		GroupChanged event{ group.GetId(), group.GetLeader() };
		for (const uint64 member : std::views::keys(group.GetMembers()))
		{
			event.members.push_back(member);
		}
		m_bus.Publish(Self, std::move(event));
	}

	void GroupService::SendResult(const uint64 character, const PartyOperation operation, const PartyResult result, const String& name)
	{
		SendTo(character, GroupResult{ character, static_cast<uint8>(operation), static_cast<uint8>(result), name });
	}

	template<class... Parameters, class... Arguments>
	void GroupService::Store(const uint64 groupId, void(IGroupDatabase::*method)(Parameters...), Arguments&&... arguments)
	{
		m_database.asyncRequestKeyed(groupId, [groupId](const bool success)
		{
			if (!success)
			{
				ELOG("Could not store a change of group " << groupId << ": it is lost when the realm restarts");
			}
		}, method, std::forward<Arguments>(arguments)...);
	}
}
