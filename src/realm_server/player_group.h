#pragma once

#include "base/typedefs.h"
#include "database.h"
#include "game/group.h"

#include <map>
#include <memory>
#include <type_traits>

#include "player.h"
#include "player_manager.h"
#include "base/countdown.h"
#include "base/linear_set.h"
#include "game/game.h"


namespace mmo
{
	struct GroupData;
	class Player;
	struct IDatabase;
	class PlayerManager;
	class ShardService;

	/// Gets the status of an online member as another member sees it (group_member_status flags).
	/// Players in different instances of the same map cannot meet, although the map is the same.
	[[nodiscard]] inline uint16 GetReportedMemberStatus(const MapId memberMap, const InstanceId& memberInstance, const MapId viewerMap, const InstanceId& viewerInstance)
	{
		const bool isInOtherShard = memberMap == viewerMap && !memberInstance.is_nil() && !viewerInstance.is_nil() && memberInstance != viewerInstance;
		return static_cast<uint16>(group_member_status::Online | (isInOtherShard ? group_member_status::OtherShard : 0));
	}

	/// Represents a party/raid group and its membership state.
	class PlayerGroup final : public std::enable_shared_from_this<PlayerGroup>
	{
	public:
		signal<void(PlayerGroup&)> loaded;

	public:
		static std::map<uint64, std::shared_ptr<PlayerGroup>> ms_groupsById;

	public:

		typedef std::map<uint64, GroupMemberSlot> MembersByGUID;
		typedef LinearSet<uint64> InvitedMembers;
		typedef std::map<uint32, InstanceId> InstancesByMap;

	public:
		/// Creates a new instance of a player group. Note that a group has to be
		/// created using the create method before it will be valid.
		explicit PlayerGroup(uint64 id, PlayerManager& playerManager, AsyncGroupDatabase database, TimerQueue& timers, ShardService& shardService);

		/// Preloads group data asynchronously.
		void Preload();

		/// Restores the group from the database.
		bool CreateFromDatabase();

		/// Creates the group and setup a leader.
		void Create(uint64 leaderGuid, const String& leaderName);

		void NotifyMemberDisconnected(uint64 memberGuid);

		/// Changes the loot method.
		void SetLootMethod(LootMethod method, uint64 lootMaster, uint32 lootThreshold);

		/// Sets a new group leader. The new leader has to be a member of this group.
		void SetLeader(uint64 guid);

		/// Sets a new group assistant.
		void SetAssistant(uint64 guid, uint8 flags);

		/// Adds a guid to the list of pending invites.
		PartyResult AddInvite(uint64 inviteGuid);

		/// Adds a new member to the group. The group member has to be invited first.
		PartyResult AddMember(uint64 memberGuid, const String& memberName);

		/// Gets a member guid by character name.
		uint64 GetMemberGuid(const String& name) const;

		/// Removes a member from the group.
		void RemoveMember(uint64 guid);

		/// Removes an invite for the given guid.
		bool RemoveInvite(uint64 guid);

		/// Sends a group update message to all members of the group.
		void SendUpdate();

		/// Disbands the group.
		void Disband(bool silent);

		/// Sends the members to the shard of the group on every map. To be called when a member arrived.
		void GatherMembers();

		/// Returns the instance binding for a map, if any.
		InstanceId InstanceBindingForMap(uint32 map);

		/// Adds an instance binding for a map.
		bool AddInstanceBinding(InstanceId instance, uint32 map);

		/// Returns every instance binding of the group as map id -> instance id.
		const InstancesByMap& GetInstanceBindings() const { return m_instances; }

		/// Removes the instance binding for a specific map.
		void RemoveInstanceBinding(uint32 map);

		/// Removes any instance binding that matches a specific instance id.
		void RemoveInstanceBindingByInstanceId(InstanceId instanceId);

		/// Converts the group into a raid group.
		void ConvertToRaidGroup();

		/// Returns the current group type (normal, raid).
		GroupType GetType() const { return m_type; }

		/// Checks if the specified game character is a member of this group.
		bool IsMember(uint64 guid) const;

		/// Checks whether the specified guid is the group leader or an assistant.
		bool IsLeaderOrAssistant(uint64 guid) const;

		/// Returns the number of group members.
		size_t GetMemberCount() const { return m_members.size(); }

		/// Returns a const reference to the map of group members, keyed by character GUID.
		const MembersByGUID& GetMembers() const { return m_members; }

		/// Determines whether this group has been created.
		bool IsCreated() const { return m_leaderGUID != 0; }

		/// Determines whether this group is full already.
		bool IsFull() const { return (m_type == group_type::Normal ? m_members.size() >= 5 : m_members.size() >= 40); }

		/// Gets the groups loot method.
		LootMethod GetLootMethod() const { return m_lootMethod; }

		/// Gets the group's loot quality threshold.
		[[nodiscard]] uint8 GetLootThreshold() const { return static_cast<uint8>(m_lootTreshold); }

		/// Gets the loot master's GUID (valid when loot method is MasterLoot).
		[[nodiscard]] uint64 GetLootMasterGuid() const { return m_lootMaster; }

		/// Gets the group leaders GUID.
		uint64 GetLeader() const { return m_leaderGUID; }

		/// Gets the group id.
		uint64 GetId() const { return m_id; }

		/// Returns true if the group has finished loading.
		bool IsLoaded() const { return m_leaderGUID != 0 && !m_loading; }

		/// Broadcasts a network packet to all party mambers.
		/// @param creator Function pointer to the network packet writer method.
		/// @param except Optional array of character guids to exclude from the broadcast. May be nullptr.
		/// @param causer GUID of the character who caused this broadcast (if any). This is used for ignore list check right now.
		///               If the packet should be sent, even if the causer is ignored, 0 should be provided.
		template<class F>
		void BroadcastPacket(F creator, std::vector<uint64>* except = nullptr, uint64 causer = 0)
		{
			for (auto& member : m_members)
			{
				if (except)
				{
					bool exclude = false;
					for (const auto& exceptGuid : *except)
					{
						if (member.first == exceptGuid)
						{
							exclude = true;
							break;
						}
					}

					if (exclude)
						continue;
				}

				if (auto player = m_playerManager.GetPlayerByCharacterGuid(member.first))
				{
					// A creator that takes the receiving player builds a packet of its own for everybody.
					if constexpr (std::is_invocable_v<F&, game::OutgoingPacket&, const Player&>)
					{
						const Player& viewer = *player;
						player->SendPacket([&creator, &viewer](game::OutgoingPacket& packet) { creator(packet, viewer); });
					}
					else
					{
						player->SendPacket(creator);
					}
				}
			}
		}

	private:
		void OnLoad(const GroupData& groupData);

		/// This method should be called after a certain amount after the group leader has disconnected. It will
		/// check if the group leader is still disconnected and if so, it will choose a new group leader who is
		/// currently online. Does nothing if the group leader is online again while this is being called.
		void OnLeaderDisconnectedCallback();

	private:

		uint64 m_id;
		PlayerManager& m_playerManager;
		AsyncGroupDatabase m_database;
		TimerQueue& m_timers;
		ShardService& m_shardService;
		bool m_loading = false;
		uint64 m_leaderGUID;
		String m_leaderName;
		GroupType m_type;
		MembersByGUID m_members;	// This is the map of actual party members.
		InvitedMembers m_invited;	// This is a list of pending member invites
		LootMethod m_lootMethod;
		uint8 m_lootTreshold;
		uint64 m_lootMaster;
		InstancesByMap m_instances;
		Countdown m_leaderDisconnectedCountdown;
		scoped_connection m_leaderDisconnected;
	};
}
