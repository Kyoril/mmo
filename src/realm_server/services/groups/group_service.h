// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "group.h"
#include "group_messages.h"

#include "base/id_generator.h"
#include "database.h"
#include "services/directory/directory_messages.h"

#include <map>
#include <set>
#include <unordered_map>

namespace mmo
{
	/// Owns the groups: members, leader, loot rules and invitations. Every worker with a member hears about each change.
	///
	/// Changes show at once and are written behind, in the order they were made. Requests name the character; the
	/// group is always the one it is a member of.
	class GroupService final : public NonCopyable
	{
	public:
		/// How long a group waits for its leader before somebody else leads it.
		static constexpr GameTime LeaderAwayLimit = constants::OneMinute;

	public:
		explicit GroupService(MessageBus& bus, AsyncGroupDatabase& database);

	public:
		/// Loads all groups. Has to be done before anybody logs in.
		/// @remarks Throws in the message loop if it fails: a realm without its groups must not start.
		void Load();

		/// Whether all groups are loaded.
		[[nodiscard]] bool IsLoaded() const { return m_isLoaded; }

		/// Everybody who was online before this hub has been heard of. Shows all groups to their workers. Leaders who are not there are
		/// away from now on.
		void OnServicesOpen(GameTime now);

		/// Gives the groups whose leader is away for too long to somebody who is there. To be called every second.
		void Update(GameTime now);

	private:
		/// A session that plays a character, or is about to.
		struct Session
		{
			WorkerId worker = 0;
			uint64 id = 0;
			bool isInWorld = false;
		};

		struct KnownCharacter
		{
			String name;

			/// In the order they were opened. Two for a moment, while a login replaces an older one.
			std::vector<Session> sessions;
		};

		struct Invitation
		{
			uint64 group = 0;
			uint64 inviter = 0;

			/// Who is invited.
			String name;

			/// The session that shows it, and its worker.
			WorkerId worker = 0;
			uint64 session = 0;
		};

	private:
		[[nodiscard]] GroupRoster OnOpen(WorkerId worker, const OpenGroup& request);
		void OnInvite(const InviteToGroup& message);
		void OnFoundForInvitation(uint64 inviter, const String& name, const std::optional<CharacterFound>& found);
		void OnAccept(uint64 character);
		void OnRemove(const RemoveFromGroup& message);
		void OnLeave(uint64 character);
		void OnDisband(uint64 character);
		void OnSetLoot(const SetGroupLoot& message);

		void OnOnline(const CharacterOnline& event);
		void OnInWorld(const CharacterInWorld& event);
		void OnSessionEnded(uint64 character, WorkerId worker, uint64 session);
		void OnWorkerGone(WorkerId worker);
		void OnRenamed(const CharacterRenamed& event);
		void OnDeleted(uint64 character);

		void OnLoaded(const std::vector<GroupData>& groups);

		/// Ends the invitation of a character that does not join, if it has one.
		void EndInvitation(uint64 character);

		/// Takes over a group that is not known yet.
		Group& AddGroup(Group group);

		/// Takes a member out of its group, which ends if nobody else would be left with somebody.
		void RemoveMember(Group& group, uint64 character);
		void Disband(uint64 groupId, bool isSilent);

		/// Gets the online member with the lowest id, 0 if nobody is online.
		[[nodiscard]] uint64 FindFollower(const Group& group) const;

		/// Makes a member the leader, and the loot master if the leader was it.
		static void HandOver(Group& group, uint64 character);

		/// Writes the leader and the loot rules if they are not what they were.
		void StoreLeadership(const Group& group, uint64 previousLeader, const GroupLoot& previousLoot);

		/// Gets the group of a character, or nullptr if it is in none.
		[[nodiscard]] Group* FindGroupOf(uint64 character);

		/// Gets the session that counts for a character, or nullptr if it has none: the newest one in the world, else
		/// the newest one.
		[[nodiscard]] const Session* FindSession(uint64 character) const;
		[[nodiscard]] bool IsOnline(uint64 character) const;

		/// Gets the workers that have a session of a member.
		[[nodiscard]] std::set<WorkerId> GetWorkers(const Group& group) const;
		[[nodiscard]] std::set<WorkerId> GetWorkers(uint64 character) const;
		[[nodiscard]] GroupRoster MakeRoster(const Group& group) const;

		/// Tells the workers of the members how the group is now, and notes whether it misses its leader.
		/// @param moreWorkers Workers of who is no member any more.
		void ShowGroup(const Group& group, std::set<WorkerId> moreWorkers = {});
		void WatchLeader(const Group& group);
		void PublishGroup(const Group& group);
		void SendResult(uint64 character, PartyOperation operation, PartyResult result, const String& name = String());

		/// Sends a message to the worker of a character. Dropped if there is none.
		template<class T>
		void SendTo(const uint64 character, T message)
		{
			if (const Session* const session = FindSession(character))
			{
				m_bus.Send(Endpoint::Service(ServiceId::Groups), Endpoint::Worker(session->worker), std::move(message));
			}
		}

		/// Writes a change of a group to the database. Changes of one group are written in the order they were made. Those
		/// of different groups are not, so a write must not touch what another group stored, not even for the same
		/// character. In one order for all, many new groups at once would hold up the saves of characters.
		template<class... Parameters, class... Arguments>
		void Store(uint64 groupId, void(IGroupDatabase::*method)(Parameters...), Arguments&&... arguments);

	private:
		MessageBus& m_bus;
		AsyncGroupDatabase& m_database;
		bool m_isLoaded = false;

		/// The groups the workers of the last hub know, until the services open.
		std::map<uint64, std::set<WorkerId>> m_returnedGroups;
		IdGenerator<uint64> m_groupIds{ 1 };
		std::unordered_map<uint64, Group> m_groups;

		/// The group of every character that is in one.
		std::unordered_map<uint64, uint64> m_groupOf;

		/// Everybody who has a session.
		std::unordered_map<uint64, KnownCharacter> m_characters;

		/// By invited character.
		std::unordered_map<uint64, Invitation> m_invitations;

		/// Since when groups with somebody online miss their leader.
		std::map<uint64, GameTime> m_leaderAway;
		GameTime m_now = 0;
	};
}
