// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "messaging/message_lists.h"
#include "services/groups/group_messages.h"

#include "game/game.h"
#include "game/group.h"

#include <map>
#include <set>
#include <unordered_map>
#include <vector>

namespace mmo
{
	/// Worker to worker: how a member of a group is doing. Ignored for recipients who are gone.
	struct GroupMemberStats
	{
		static constexpr MessageId Id = MessageId::GroupMemberStats;

		uint64 character = 0;
		uint16 health = 0;
		uint16 maxHealth = 0;
		uint8 powerType = 0;
		uint16 power = 0;
		uint16 maxPower = 0;
		uint8 level = 0;
		uint32 map = 0;
		InstanceId instance;
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
		std::vector<uint64> recipients;

		void Write(io::Writer& writer) const
		{
			writer
				<< io::write<uint64>(character) << io::write<uint16>(health) << io::write<uint16>(maxHealth) << io::write<uint8>(powerType) << io::write<uint16>(power) << io::write<uint16>(maxPower)
				<< io::write<uint8>(level) << io::write<uint32>(map) << instance << io::write<float>(x) << io::write<float>(y) << io::write<float>(z);
			WriteList(writer, recipients);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader
				>> io::read<uint64>(character) >> io::read<uint16>(health) >> io::read<uint16>(maxHealth) >> io::read<uint8>(powerType) >> io::read<uint16>(power) >> io::read<uint16>(maxPower)
				>> io::read<uint8>(level) >> io::read<uint32>(map) >> instance >> io::read<float>(x) >> io::read<float>(y) >> io::read<float>(z))
				&& ReadList(reader, recipients);
		}
	};

	/// Worker to worker: show this group chat message to these players. Ignored for recipients who are gone.
	struct GroupText
	{
		static constexpr MessageId Id = MessageId::GroupText;

		uint64 sender = 0;

		/// ChatType::Group or ChatType::Raid.
		uint8 type = 0;
		String text;
		std::vector<uint64> recipients;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(sender) << io::write<uint8>(type) << io::write_dynamic_range<uint16>(text);
			WriteList(writer, recipients);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint64>(sender) >> io::read<uint8>(type) >> io::read_container<uint16>(text)) && ReadList(reader, recipients); }
	};

	/// Worker to worker: show these players what a member of their group points at. Ignored for recipients who are gone.
	struct GroupPing
	{
		static constexpr MessageId Id = MessageId::GroupPing;

		uint64 sender = 0;

		/// Whether it is a unit instead of a place.
		uint8 isUnit = 0;
		uint64 unit = 0;
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
		std::vector<uint64> recipients;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(sender) << io::write<uint8>(isUnit) << io::write<uint64>(unit) << io::write<float>(x) << io::write<float>(y) << io::write<float>(z);
			WriteList(writer, recipients);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint64>(sender) >> io::read<uint8>(isUnit) >> io::read<uint64>(unit) >> io::read<float>(x) >> io::read<float>(y) >> io::read<float>(z)) && ReadList(reader, recipients);
		}
	};

	/// What a new roster means for the characters of this worker.
	struct RosterChange
	{
		/// All members, also those who joined.
		std::vector<uint64> members;

		/// Members now, but not before.
		std::vector<uint64> joined;

		/// Members before, but not now.
		std::vector<uint64> removed;

		/// Whether somebody else leads the group than before. Not set if it was not known before.
		bool isNewLeader = false;

		/// Whether the loot rules are others than before. Not set if the group was not known before.
		bool isNewLoot = false;
	};

	/// Knows the groups of the characters a worker plays, as the group service told it.
	class GroupSessions final
	{
	public:
		/// A session is going to play a character, instead of any other.
		void Begin(uint64 session, uint64 character);

		/// The session plays no character any more. Harmless if it did not.
		void Remove(uint64 session);

		/// A group is like this now. Forgotten if nobody here is a member.
		RosterChange SetRoster(const GroupRoster& roster);

		/// A group does not exist any more.
		/// @returns Its members here.
		std::vector<uint64> Disband(uint64 group);

		/// Gets the group of a character that is played here, or nullptr if it is in none.
		[[nodiscard]] const GroupRoster* GetRoster(uint64 character) const;

		/// Whether a character that is played here has an online group member on this worker. What another worker reports of
		/// the member is early or late, and would show it as online.
		[[nodiscard]] bool IsOnline(uint64 viewer, uint64 member, WorkerId worker) const;

		/// Gets the online members of the group of a character, itself included, by worker. Empty without a group.
		/// @param except Who is left out.
		[[nodiscard]] std::map<WorkerId, std::vector<uint64>> GetOnline(uint64 character, const std::vector<uint64>& except = {}) const;

	private:
		void Forget(uint64 group);
		[[nodiscard]] bool IsPlayed(const uint64 character) const { return m_played.contains(character); }

	private:
		/// Characters by session.
		std::unordered_map<uint64, uint64> m_sessions;

		/// How many sessions play a character.
		std::unordered_map<uint64, uint32> m_played;

		/// Groups with at least one member here.
		std::unordered_map<uint64, GroupRoster> m_rosters;

		/// The group of every member of these groups.
		std::unordered_map<uint64, uint64> m_groupOf;
	};

	/// Gets the status of an online member as another member sees it (group_member_status flags).
	/// Players in different instances of the same map cannot meet, although the map is the same.
	[[nodiscard]] inline uint16 GetReportedMemberStatus(const MapId memberMap, const InstanceId& memberInstance, const MapId viewerMap, const InstanceId& viewerInstance)
	{
		const bool isInOtherShard = memberMap == viewerMap && !memberInstance.is_nil() && !viewerInstance.is_nil() && memberInstance != viewerInstance;
		return static_cast<uint16>(group_member_status::Online | (isInOtherShard ? group_member_status::OtherShard : 0));
	}
}
