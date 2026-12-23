
#include "player_group.h"

#include "database.h"
#include "shard_service.h"
#include "world.h"
#include "log/log_exception.h"

namespace mmo
{
	// Implementation. Will store all available player group instances by their id.
	std::map<uint64, std::shared_ptr<PlayerGroup>> PlayerGroup::ms_groupsById;

	PlayerGroup::PlayerGroup(const uint64 id, PlayerManager& playerManager, AsyncGroupDatabase database, TimerQueue& timers, ShardService& shardService)
		: m_id(id)
		, m_playerManager(playerManager)
		, m_database(std::move(database))
		, m_timers(timers)
		, m_shardService(shardService)
		, m_leaderGUID(0)
		, m_type(group_type::Normal)
		, m_lootMethod(loot_method::GroupLoot)
		, m_lootTreshold(2)
		, m_lootMaster(0)
		, m_leaderDisconnectedCountdown(m_timers)
	{
		m_leaderDisconnected = m_leaderDisconnectedCountdown.ended.connect(this, &PlayerGroup::OnLeaderDisconnectedCallback);
	}

	void PlayerGroup::Preload()
	{
		ASSERT(!IsLoaded());

		// Save group for later user
		ms_groupsById[m_id] = shared_from_this();
	}

	bool PlayerGroup::CreateFromDatabase()
	{
		// Already created once
		if (m_leaderGUID != 0 || m_loading)
		{
			return true;
		}

		m_loading = true;

		std::weak_ptr weakThis = shared_from_this();
		auto handler = [weakThis](const std::optional<GroupData>& groupData)
		{
			auto strongThis = weakThis.lock();
			if (!strongThis)
			{
				return;
			}

			if (groupData)
			{
				strongThis->OnLoad(*groupData);
			}
			else
			{
				ELOG("Failed to load group data from database!");
			}
		};

		m_database.asyncRequestKeyed(m_id, std::move(handler), &IGroupDatabase::LoadGroup, m_id);

		return true;
	}

	void PlayerGroup::Create(const uint64 leaderGuid, const String& leaderName)
	{
		// Already created once
		if (m_leaderGUID != 0 || m_loading)
		{
			return;
		}
		
		// Save group leader values
		m_leaderGUID = leaderGuid;
		m_leaderName = leaderName;

		// Add the leader as a group member
		auto& newMember = m_members[m_leaderGUID];
		newMember.name = m_leaderName;
		newMember.group = 0;
		newMember.assistant = false;

		// Save group
		ms_groupsById[m_id] = shared_from_this();

		auto handler = [](bool success){ };
		m_database.asyncRequestKeyed(m_id, std::move(handler), &IGroupDatabase::CreateGroup, m_id, m_leaderGUID, static_cast<uint8>(m_lootMethod), m_lootTreshold);
	}

	void PlayerGroup::NotifyMemberDisconnected(uint64 memberGuid)
	{
		// Called whenever a member disconnected

		// Was this the leader?
		if (memberGuid == m_leaderGUID)
		{
			ILOG("Party leader disconnected, starting countdown to set new leader");

			// Trigger leader callback countdown after 1 minute
			m_leaderDisconnectedCountdown.SetEnd(GetAsyncTimeMs() + constants::OneMinute);
		}
	}

	void PlayerGroup::SetLootMethod(const LootMethod method, const uint64 lootMaster, const uint32 lootThreshold)
	{
		ASSERT(m_leaderGUID != 0);

		m_lootMethod = method;
		m_lootTreshold = lootThreshold;
		m_lootMaster = lootMaster;

		// Persist to database
		auto handler = [](bool success) {};
		m_database.asyncRequestKeyed(m_id, std::move(handler), &IGroupDatabase::SetGroupLootMethod, m_id, static_cast<uint8>(m_lootMethod), m_lootMaster, static_cast<uint8>(m_lootTreshold));
	}

	bool PlayerGroup::IsMember(const uint64 guid) const
	{
		ASSERT(m_leaderGUID != 0);

		if (m_leaderGUID == guid) return true;

		const auto it = m_members.find(guid);
		return (it != m_members.end());
	}

	void PlayerGroup::SetLeader(const uint64 guid)
	{
		// New character has to be a member of this group
		const auto it = m_members.find(guid);
		if (it == m_members.end())
		{
			WLOG("Trying to set a non-member as group leader!");
			return;
		}

		m_leaderGUID = it->first;
		m_leaderName = it->second.name;
		DLOG("Changed group leader to " << m_leaderName);

		BroadcastPacket([&](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::GroupSetLeader);
			packet << io::write<uint64>(m_leaderGUID);
			packet.Finish();
		});

		auto handler = [](bool success) {};
		m_database.asyncRequestKeyed(m_id, std::move(handler), &IGroupDatabase::SetGroupLeader, m_id, m_leaderGUID);

		GatherMembers();
	}

	PartyResult PlayerGroup::AddMember(const uint64 memberGuid, const String& memberName)
	{
		ASSERT(m_leaderGUID != 0);

		if (!m_invited.contains(memberGuid))
		{
			return party_result::NotInYourParty;
		}

		// Remove from invite list
		m_invited.remove(memberGuid);

		// Already full?
		if (IsFull())
		{
			return party_result::PartyFull;
		}

		// Create new group member
		auto& newMember = m_members[memberGuid];
		newMember.status = 1;
		newMember.name = memberName;
		newMember.group = 0;
		newMember.assistant = false;

		// Update group list
		SendUpdate();

		// Make sure that all group members know about us
		for (const auto& it : m_members)
		{
			const auto player = m_playerManager.GetPlayerByCharacterGuid(it.first);
			if (!player)
			{
				// TODO
				continue;
			}

			for (const auto& it2 : m_members)
			{
				if (it2.first == it.first)
				{
					continue;
				}

				const auto player2 = m_playerManager.GetPlayerByCharacterGuid(it2.first);
				if (!player2)
				{
					// TODO
					continue;
				}

				// Spawn that player for us
				//player->sendPacket(
				//	std::bind(game::server_write::partyMemberStats, std::placeholders::_1, std::cref(*player2->getGameCharacter())));
			}
		}

		// Update database
		auto handler = [](bool success) {};
		m_database.asyncRequestKeyed(m_id, std::move(handler), &IGroupDatabase::AddGroupMember, m_id, memberGuid);

		GatherMembers();

		return party_result::Ok;
	}

	PartyResult PlayerGroup::AddInvite(uint64 inviteGuid)
	{
		ASSERT(m_leaderGUID != 0);

		// Can't invite any more members since this group is full already.
		if (IsFull())
		{
			return party_result::PartyFull;
		}

		m_invited.add(inviteGuid);
		return party_result::Ok;
	}

	void PlayerGroup::RemoveMember(const uint64 guid)
	{
		ASSERT(m_leaderGUID != 0);

		// SetGroup(nullptr) below may drop the last strong reference: a group already erased from
		// ms_groupsById is held only by its members. Keep ourselves alive until we return.
		const auto self = shared_from_this();

		const auto it = m_members.find(guid);
		if (it != m_members.end())
		{
			if (m_members.size() <= 2)
			{
				Disband(false);
				return;
			}
			else
			{
				if (const auto player = m_playerManager.GetPlayerByCharacterGuid(guid))
				{
					if (const auto node = player->GetOwningWorld())
					{
						node->NotifyPlayerGroupChanged(guid, 0);
					}

					// Send new group list notification with empty group data
					player->SendPacket([](game::OutgoingPacket& packet)
						{
							packet.Start(game::realm_client_packet::GroupList);
							packet
								<< io::write<uint8>(0)
								<< io::write<uint8>(0)
								<< io::write<uint8>(0)
								<< io::write<uint64>(0);
							packet.Finish();
						});
					player->SetGroup(nullptr);
				}

				m_members.erase(it);
				m_shardService.OnLeftGroup(guid);

				if (m_leaderGUID == guid && !m_members.empty())
				{
					const auto firstMember = m_members.begin();
					if (firstMember != m_members.end())
					{
						SetLeader(firstMember->first);
					}
				}

				SendUpdate();

				// Remove from database
				auto handler = [](bool success) {};
				m_database.asyncRequestKeyed(m_id, std::move(handler), &IGroupDatabase::RemoveGroupMember, m_id, guid);
			}
		}
	}

	bool PlayerGroup::RemoveInvite(const uint64 guid)
	{
		ASSERT(m_leaderGUID != 0);

		if (!m_invited.contains(guid))
		{
			WLOG("Trying to remove a non-invited member from the invite list!");
			return false;
		}

		m_invited.remove(guid);

		// Check if group is empty
		if (m_members.size() < 2)
		{
			Disband(true);
		}

		return true;
	}

	void PlayerGroup::SendUpdate()
	{
		ASSERT(m_leaderGUID != 0);

		// Update member status
		for (auto& member : m_members)
		{
			const auto player = m_playerManager.GetPlayerByCharacterGuid(member.first);
			if (!player)
			{
				member.second.status = group_member_status::Offline;
			}
			else
			{
				member.second.status = group_member_status::Online;
			}
		}

		ASSERT(!m_members.empty());

		// Send to every group member
		for (auto& member : m_members)
		{
			auto player = m_playerManager.GetPlayerByCharacterGuid(member.first);
			if (!player)
			{
				continue;
			}

			// Send packet
			player->SendPacket([this, &member, &player](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::GroupList);
					packet
						<< io::write<uint8>(m_type)
						<< io::write<uint8>(member.second.assistant ? 1 : 0)
						<< io::write<uint8>(m_members.size() - 1);
					for (const auto& memberToSend : m_members)
					{
						// Skip receiving member itself
						if (memberToSend.first == member.first)
						{
							continue;
						}

						packet
							<< io::write_dynamic_range<uint8>(memberToSend.second.name)
							<< io::write<uint64>(memberToSend.first)
							<< io::write<uint8>(memberToSend.second.status)
							<< io::write<uint8>(memberToSend.second.group)
							<< io::write<uint8>(memberToSend.second.assistant ? 1 : 0);
					}
					packet << io::write<uint64>(m_leaderGUID);
					if (m_members.size() > 1)
					{
						packet
							<< io::write<uint8>(m_lootMethod)
							<< io::write<uint64>(m_lootMaster)
							<< io::write<uint8>(m_lootTreshold);
					}
					packet.Finish();
				});
		}
	}

	void PlayerGroup::Disband(const bool silent)
	{
		ASSERT(m_leaderGUID != 0);

		// SetGroup(nullptr) below may drop the last strong reference (see RemoveMember), and the
		// erase from ms_groupsById at the end may too. Keep ourselves alive until we return.
		const auto self = shared_from_this();

		if (!silent)
		{
			BroadcastPacket([](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::GroupDestroyed);
					packet.Finish();
				});
		}

		m_shardService.ForgetGroup(m_id);

		const auto memberList = m_members;
		for (auto& it : memberList)
		{
			const auto player = m_playerManager.GetPlayerByCharacterGuid(it.first);
			if (player)
			{
				auto node = player->GetOwningWorld();
				if (node)
				{
					node->NotifyPlayerGroupChanged(it.first, 0);
				}

				// If the group is reset for every player, the group will be deleted!
				//player->sendPacket(
				//	std::bind(game::server_write::groupListRemoved, std::placeholders::_1));
				player->SetGroup(nullptr);
			}
		}

		// Remove from database
		auto handler = [](bool success) {};
		m_database.asyncRequestKeyed(m_id, std::move(handler), &IGroupDatabase::DisbandGroup, m_id);

		// Erase group from the global list of all groups
		const auto it = ms_groupsById.find(m_id);
		if (it != ms_groupsById.end())
		{
			ms_groupsById.erase(it);
		}
	}

	uint64 PlayerGroup::GetMemberGuid(const String& name) const
	{
		ASSERT(m_leaderGUID != 0);

		for (auto& member : m_members)
		{
			if (member.second.name == name)
			{
				return member.first;
			}
		}

		return 0;
	}

	InstanceId PlayerGroup::InstanceBindingForMap(const uint32 map)
	{
		ASSERT(m_leaderGUID != 0);

		const auto it = m_instances.find(map);
		if (it != m_instances.end())
		{
			return it->second;
		}

		return {};
	}

	bool PlayerGroup::AddInstanceBinding(const InstanceId instance, const uint32 map)
	{
		ASSERT(m_leaderGUID != 0);

		const auto it = m_instances.find(map);
		if (it != m_instances.end())
		{
			if (it->second == instance)
			{
				return false;
			}

			it->second = instance;
			return true;
		}

		m_instances[map] = instance;
		return true;
	}

	void PlayerGroup::RemoveInstanceBinding(const uint32 map)
	{
		m_instances.erase(map);
	}

	void PlayerGroup::RemoveInstanceBindingByInstanceId(InstanceId instanceId)
	{
		for (auto it = m_instances.begin(); it != m_instances.end(); )
		{
			if (it->second == instanceId)
			{
				it = m_instances.erase(it);
			}
			else
			{
				++it;
			}
		}
	}

	void PlayerGroup::ConvertToRaidGroup()
	{
		ASSERT(m_leaderGUID != 0);

		if (m_type == group_type::Raid)
		{
			return;
		}

		m_type = group_type::Raid;
		SendUpdate();
	}

	void PlayerGroup::SetAssistant(const uint64 guid, const uint8 flags)
	{
		ASSERT(m_leaderGUID != 0);

		auto it = m_members.find(guid);
		if (it != m_members.end())
		{
			it->second.assistant = (flags != 0);
			SendUpdate();
		}
	}

	bool PlayerGroup::IsLeaderOrAssistant(const uint64 guid) const
	{
		ASSERT(m_leaderGUID != 0);

		const auto it = m_members.find(guid);
		if (it != m_members.end())
		{
			return (it->first == m_leaderGUID || it->second.assistant);
		}

		return false;
	}

	void PlayerGroup::OnLoad(const GroupData& groupData)
	{
		ASSERT(m_loading);

		m_leaderGUID = groupData.leaderGuid;
		m_leaderName = groupData.leaderName;
		m_lootMethod = static_cast<LootMethod>(groupData.lootMethod);
		m_lootTreshold = groupData.lootThreshold;
		m_lootMaster = groupData.lootMaster;
		m_loading = false;

		bool leaderIsOnline = false;

		for (const auto& member : groupData.members)
		{
			// Add group member
			auto& newMember = m_members[member.guid];
			newMember.name = member.name;
			newMember.group = 0;
			newMember.assistant = false;
			newMember.status = group_member_status::Offline;
			if (m_playerManager.GetPlayerByCharacterGuid(member.guid))
			{
				newMember.status = group_member_status::Online;
				if (member.guid == m_leaderGUID)
				{
					leaderIsOnline = true;
				}
			}
		}

		if (!leaderIsOnline)
		{
			WLOG("Group leader is offline, starting countdown to set new leader");
			m_leaderDisconnectedCountdown.SetEnd(GetAsyncTimeMs() + constants::OneMinute);
		}

		loaded(*this);
		GatherMembers();
	}

	void PlayerGroup::GatherMembers()
	{
		ASSERT(m_leaderGUID != 0);

		std::vector<uint64> members;
		members.reserve(m_members.size());
		for (const auto& [guid, member] : m_members)
		{
			members.push_back(guid);
		}
		m_shardService.ReconcileGroup(m_id, m_leaderGUID, members);
	}

	void PlayerGroup::OnLeaderDisconnectedCallback()
	{
		// Check if the leader is currently offline
		if (m_playerManager.GetPlayerByCharacterGuid(m_leaderGUID))
		{
			// Leader is online - we can ignore this callback
			return;
		}

		// Time to determine a new group leader
		for (const auto& member : m_members)
		{
			if (member.first != m_leaderGUID)
			{
				SetLeader(member.first);
				break;
			}
		}
	}
}
