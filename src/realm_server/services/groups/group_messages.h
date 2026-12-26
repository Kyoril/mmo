// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "messaging/message_lists.h"

#include <vector>

namespace mmo
{
	/// A member as the workers know it.
	struct GroupMember
	{
		uint64 character = 0;
		String name;

		/// Whether the member is in the world.
		uint8 isOnline = 0;

		/// Where the member plays. Means nothing if it is offline.
		WorkerId worker = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name) << io::write<uint8>(isOnline) << io::write<uint16>(worker); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name) >> io::read<uint8>(isOnline) >> io::read<uint16>(worker); }
	};

	/// Groups to worker: this is a group now. Goes to every worker with a session of a member, and to the worker of a
	/// member who is none any more. Also the answer to OpenGroup.
	struct GroupRoster
	{
		static constexpr MessageId Id = MessageId::GroupRoster;

		/// 0 as the answer for a character without a group; the other fields mean nothing then.
		uint64 group = 0;
		uint64 leader = 0;
		uint8 lootMethod = 0;
		uint64 lootMaster = 0;
		uint8 lootThreshold = 0;
		std::vector<GroupMember> members;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(group) << io::write<uint64>(leader) << io::write<uint8>(lootMethod) << io::write<uint64>(lootMaster) << io::write<uint8>(lootThreshold);
			WriteList(writer, members);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint64>(group) >> io::read<uint64>(leader) >> io::read<uint8>(lootMethod) >> io::read<uint64>(lootMaster) >> io::read<uint8>(lootThreshold))
				&& ReadList(reader, members);
		}
	};

	/// Request to groups: a session is going to play a character. What is its group? From now on the worker hears about
	/// every change, until the session ends.
	struct OpenGroup
	{
		static constexpr MessageId Id = MessageId::OpenGroup;
		using Answer = GroupRoster;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Worker to groups: the session does not play the character after all.
	struct CloseGroup
	{
		static constexpr MessageId Id = MessageId::CloseGroup;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Worker to groups: a character invites somebody, and founds a group if it has none. Answered with GroupResult.
	struct InviteToGroup
	{
		static constexpr MessageId Id = MessageId::InviteToGroup;

		uint64 character = 0;

		/// Upper and lower case count.
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name); }
	};

	/// Worker to groups: a character accepts its invitation. Answered with GroupResult if it cannot join any more.
	struct AcceptGroupInvitation
	{
		static constexpr MessageId Id = MessageId::AcceptGroupInvitation;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Worker to groups: a character declines its invitation. Ignored if there is none any more.
	struct DeclineGroupInvitation
	{
		static constexpr MessageId Id = MessageId::DeclineGroupInvitation;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Worker to groups: a character removes somebody from the group it leads. Answered with GroupResult if it cannot.
	struct RemoveFromGroup
	{
		static constexpr MessageId Id = MessageId::RemoveFromGroup;

		uint64 character = 0;

		/// Upper and lower case count.
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name); }
	};

	/// Worker to groups: a character leaves its group. Answered with GroupResult if it has none.
	struct LeaveGroup
	{
		static constexpr MessageId Id = MessageId::LeaveGroup;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Worker to groups: a character disbands the group it leads. Answered with GroupResult if it cannot.
	struct DisbandGroup
	{
		static constexpr MessageId Id = MessageId::DisbandGroup;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Worker to groups: a character changes the loot rules of the group it leads. Ignored if it may not, or if there
	/// are no such rules.
	struct SetGroupLoot
	{
		static constexpr MessageId Id = MessageId::SetGroupLoot;

		uint64 character = 0;
		uint8 method = 0;

		/// 0 for the leader. Only counts for master loot.
		uint64 master = 0;
		uint8 threshold = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint8>(method) << io::write<uint64>(master) << io::write<uint8>(threshold); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint8>(method) >> io::read<uint64>(master) >> io::read<uint8>(threshold); }
	};

	/// Groups to worker: ask a character whether it wants to join.
	struct GroupInvitation
	{
		static constexpr MessageId Id = MessageId::GroupInvitation;

		uint64 character = 0;
		String inviter;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(inviter); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(inviter); }
	};

	/// Groups to worker: tell a character that somebody does not join.
	struct GroupInvitationDeclined
	{
		static constexpr MessageId Id = MessageId::GroupInvitationDeclined;

		uint64 character = 0;
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name); }
	};

	/// Groups to worker: tell a character what became of its request.
	struct GroupResult
	{
		static constexpr MessageId Id = MessageId::GroupResult;

		uint64 character = 0;

		/// A party_operation.
		uint8 operation = 0;

		/// A party_result.
		uint8 result = 0;
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint8>(operation) << io::write<uint8>(result) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint8>(operation) >> io::read<uint8>(result) >> io::read_container<uint8>(name); }
	};

	/// Groups to worker: a group does not exist any more. Goes to every worker with a session of a member.
	struct GroupDisbanded
	{
		static constexpr MessageId Id = MessageId::GroupDisbanded;

		uint64 group = 0;

		/// Whether players are not told: nobody ever joined.
		uint8 isSilent = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(group) << io::write<uint8>(isSilent); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(group) >> io::read<uint8>(isSilent); }
	};

	/// Worker to groups, after another hub has taken over: a character of the worker is in this group as far as the worker knows. A change
	/// that the last hub did not write is lost, and the worker has to hear of it.
	struct GroupReturned
	{
		static constexpr MessageId Id = MessageId::GroupReturned;

		uint64 group = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(group); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(group)); }
	};

	/// Event of the group service: a group has another leader or other members. Comes for every group after the start.
	struct GroupChanged
	{
		static constexpr MessageId Id = MessageId::GroupChanged;

		uint64 group = 0;
		uint64 leader = 0;

		/// Online or not. Empty if the group does not exist any more.
		std::vector<uint64> members;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(group) << io::write<uint64>(leader);
			WriteList(writer, members);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint64>(group) >> io::read<uint64>(leader)) && ReadList(reader, members); }
	};
}
