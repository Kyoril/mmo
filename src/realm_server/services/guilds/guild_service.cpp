// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "guild_service.h"

#include "log/default_log_levels.h"

#include <ranges>
#include <stdexcept>

namespace mmo
{
	namespace
	{
		constexpr Endpoint Self = Endpoint::Service(ServiceId::Guilds);

		/// The key of all database work, so that it keeps its order. Guilds rarely change.
		constexpr uint64 DatabaseKey = database_key::Global;

		namespace command = game::guild_command;
		namespace result = game::guild_command_result;
	}

	GuildService::GuildService(MessageBus& bus, AsyncGuildDatabase& database)
		: m_bus(bus)
		, m_database(database)
	{
		bus.Handle<InviteToGuild>(Self, [this](Endpoint, const InviteToGuild& message) { OnInvite(message); });
		bus.Handle<AcceptGuildInvitation>(Self, [this](Endpoint, const AcceptGuildInvitation& message) { OnAccept(message.character); });
		bus.Handle<DeclineGuildInvitation>(Self, [this](Endpoint, const DeclineGuildInvitation& message) { OnDecline(message.character); });
		bus.Handle<RemoveFromGuild>(Self, [this](Endpoint, const RemoveFromGuild& message) { OnRemove(message); });
		bus.Handle<ChangeGuildRank>(Self, [this](Endpoint, const ChangeGuildRank& message) { OnChangeRank(message); });
		bus.Handle<LeaveGuild>(Self, [this](Endpoint, const LeaveGuild& message) { OnLeave(message.character); });
		bus.Handle<DisbandGuild>(Self, [this](Endpoint, const DisbandGuild& message) { OnDisband(message.character); });
		bus.Handle<SetGuildMotd>(Self, [this](Endpoint, const SetGuildMotd& message) { OnSetMotd(message); });
		bus.Handle<SayInGuild>(Self, [this](Endpoint, const SayInGuild& message) { OnSay(message); });
		bus.Handle<CreateGuild>(Self, [this](Endpoint, const CreateGuild& message) { OnCreate(message); });
		bus.Handle<AskGuildRoster>(Self, [this](Endpoint, const AskGuildRoster& message) { OnAskRoster(message.character); });
		bus.Answer<FindGuild>(Self, [this](Endpoint, const FindGuild& request, const std::function<void(GuildFound)>& answer) { answer(Find(request.guild)); });

		bus.Subscribe<CharacterOnline>(Self, [this](const CharacterOnline& event) { OnOnline(event); });
		bus.Subscribe<CharacterInWorld>(Self, [this](const CharacterInWorld& event) { OnInWorld(event); });
		bus.Subscribe<CharacterOffline>(Self, [this](const CharacterOffline& event) { OnOffline(event); });
		bus.Subscribe<CharacterLevelChanged>(Self, [this](const CharacterLevelChanged& event) { OnLevelChanged(event); });
		bus.Subscribe<CharacterRenamed>(Self, [this](const CharacterRenamed& event) { OnRenamed(event); });
		bus.Subscribe<CharacterDeleted>(Self, [this](const CharacterDeleted& event) { OnDeleted(event.character); });
	}

	void GuildService::Load()
	{
		ILOG("Loading guilds...");
		const GameTime startTime = GetAsyncTimeMs();

		const auto loaded = [this, startTime](const std::optional<std::vector<GuildData>>& guilds)
		{
			if (!guilds)
			{
				ELOG("Failed to load guilds!");
				throw std::runtime_error("Failed to load guilds!");
			}

			std::unordered_map<uint64, uint64> guildOfLeader;
			for (const GuildData& data : *guilds)
			{
				guildOfLeader[data.leaderGuid] = data.id;
			}

			for (GuildData data : *guilds)
			{
				if (m_guilds.contains(data.id) || !m_names.insert(data.name).second)
				{
					ELOG("Guild " << data.id << " (" << data.name << ") exists twice");
					throw std::runtime_error("Guild exists twice: " + data.name);
				}

				// A write that failed can leave a character in two guilds. It stays in the one it leads, else in
				// the first one.
				std::erase_if(data.members, [this, &data, &guildOfLeader](const GuildMember& member)
				{
					const auto led = guildOfLeader.find(member.guid);
					const bool isElsewhere = led != guildOfLeader.end() ? led->second != data.id : m_guildOf.contains(member.guid);
					if (isElsewhere)
					{
						ELOG("Character " << member.guid << " is stored in guild " << data.id << " and in another one: ignored in this one");
					}
					return isElsewhere;
				});

				m_guildIds.NotifyId(data.id);
				AddGuild(std::move(data));
			}

			ILOG("Loaded " << guilds->size() << " guilds in " << (GetAsyncTimeMs() - startTime) << " ms");
			m_isLoaded = true;
		};
		m_database.asyncRequestKeyedOrFail(DatabaseKey, loaded, [loaded]() { loaded(std::nullopt); }, &IGuildDatabase::LoadGuilds);
	}

	void GuildService::OnInvite(const InviteToGuild& message)
	{
		const OwnedGuild* const owned = RequireGuildOf(message.character, command::Invite);
		if (!owned)
		{
			return;
		}

		if (!owned->guild.HasPermission(message.character, guild_rank_permissions::Invite))
		{
			SendResult(message.character, command::Invite, result::NotAllowed);
			return;
		}

		m_bus.Request(Self, Endpoint::Service(ServiceId::Directory), FindCharacter{ message.name },
			[this, inviter = message.character, name = message.name](const std::optional<CharacterFound>& found) { OnFoundForInvitation(inviter, name, found); });
	}

	void GuildService::OnFoundForInvitation(const uint64 inviter, const String& name, const std::optional<CharacterFound>& found)
	{
		// The inviter may have left the guild or gone offline meanwhile.
		const OwnedGuild* const owned = FindGuildOf(inviter);
		const auto online = m_online.find(inviter);
		if (!owned || online == m_online.end() || !owned->guild.HasPermission(inviter, guild_rank_permissions::Invite))
		{
			return;
		}

		if (!found || !found->isOnline || !m_online.contains(found->character))
		{
			SendResult(inviter, command::Invite, result::PlayerNotFound, name);
			return;
		}

		if (m_invitations.contains(found->character))
		{
			SendResult(inviter, command::Invite, result::InvitePending, name);
			return;
		}

		if (const OwnedGuild* const other = FindGuildOf(found->character))
		{
			SendResult(inviter, command::Invite, other == owned ? result::AlreadyInGuild : result::AlreadyInOtherGuild, name);
			return;
		}

		m_invitations[found->character] = { owned->guild.GetId(), inviter };
		SendTo(found->character, GuildInvitation{ found->character, online->second.profile.name, owned->guild.GetName() });
		SendResult(inviter, command::Invite, result::Ok, name);
	}

	void GuildService::OnAccept(const uint64 character)
	{
		// A missing invitation is not an error: a second click on "accept" arrives after the first one used it up.
		const auto invitation = m_invitations.find(character);
		const auto online = m_online.find(character);
		if (invitation == m_invitations.end() || online == m_online.end())
		{
			return;
		}

		const uint64 guildId = invitation->second.guild;
		m_invitations.erase(invitation);
		if (m_guildOf.contains(character) || m_founders.contains(character))
		{
			return;
		}

		OwnedGuild& owned = m_guilds.at(guildId);
		const CharacterProfile& profile = online->second.profile;
		const uint32 rank = owned.guild.GetLowestRank();
		owned.guild.Add({ character, rank, profile.name, profile.level, profile.raceId, profile.classId });
		m_guildOf[character] = guildId;
		Store(guildId, &IGuildDatabase::AddGuildMember, guildId, character, rank);

		m_bus.Publish(Self, GuildChanged{ guildId, { character } });
		SendMembership(character, online->second);
		AddToWorker(owned, online->second.worker);
		Announce(owned, guild_event::Joined, { profile.name }, character);
	}

	void GuildService::OnDecline(const uint64 character)
	{
		const auto invitation = m_invitations.find(character);
		const auto online = m_online.find(character);
		if (invitation == m_invitations.end() || online == m_online.end())
		{
			return;
		}

		const uint64 inviter = invitation->second.inviter;
		m_invitations.erase(invitation);
		SendTo(inviter, GuildInvitationDeclined{ inviter, online->second.profile.name });
	}

	void GuildService::OnRemove(const RemoveFromGuild& message)
	{
		OwnedGuild* const owned = RequireGuildOf(message.character, command::Uninvite);
		if (!owned)
		{
			return;
		}

		const GuildMember* const found = owned->guild.FindMember(message.name);
		const result::Type check = owned->guild.CanRemove(message.character, found ? found->guid : 0);
		if (check != result::Ok)
		{
			SendResult(message.character, command::Uninvite, check, check == result::PlayerNotFound ? message.name : String());
			return;
		}

		const uint64 target = found->guid;
		const String targetName = found->name;
		RemoveMember(*owned, target);
		Announce(*owned, guild_event::Removed, { targetName });
		SendTo(target, RemovedFromGuild{ target, owned->guild.FindMember(message.character)->name });
	}

	void GuildService::OnChangeRank(const ChangeGuildRank& message)
	{
		const bool promote = message.promote != 0;
		const command::Type command = promote ? command::Promote : command::Demote;
		OwnedGuild* const owned = RequireGuildOf(message.character, command);
		if (!owned)
		{
			return;
		}

		Guild& guild = owned->guild;
		const GuildMember* const target = guild.FindMember(message.name);
		const result::Type check = guild.CanChangeRank(message.character, target ? target->guid : 0, promote);
		if (check != result::Ok)
		{
			// The name tells the player that it is about the other one, who cannot get any lower.
			const bool isLowest = !promote && target && target->rank >= guild.GetLowestRank()
				&& guild.HasPermission(message.character, guild_rank_permissions::Promote);
			SendResult(message.character, command, check, check == result::PlayerNotFound || isLowest ? message.name : String());
			return;
		}

		const uint32 rank = promote ? target->rank - 1 : target->rank + 1;
		guild.SetRank(target->guid, rank);
		Store(guild.GetId(), &IGuildDatabase::SetGuildMemberRank, guild.GetId(), target->guid, rank);
		Announce(*owned, promote ? guild_event::Promotion : guild_event::Demotion,
			{ guild.FindMember(message.character)->name, target->name, guild.GetRanks()[rank].name });
	}

	void GuildService::OnLeave(const uint64 character)
	{
		OwnedGuild* const owned = RequireGuildOf(character, command::Leave);
		if (!owned)
		{
			return;
		}

		// The leader leaving takes the guild with them.
		if (owned->guild.GetLeader() == character)
		{
			Disband(owned->guild.GetId());
			return;
		}

		const String name = owned->guild.FindMember(character)->name;
		SendResult(character, command::Leave, result::Ok);
		RemoveMember(*owned, character);
		Announce(*owned, guild_event::Left, { name });
	}

	void GuildService::OnDisband(const uint64 character)
	{
		const OwnedGuild* const owned = RequireGuildOf(character, command::Disband);
		if (!owned)
		{
			return;
		}

		if (owned->guild.GetLeader() != character)
		{
			SendResult(character, command::Disband, result::NotAllowed);
			return;
		}

		Disband(owned->guild.GetId());
	}

	void GuildService::OnSetMotd(const SetGuildMotd& message)
	{
		OwnedGuild* const owned = FindGuildOf(message.character);
		if (!owned || !owned->guild.HasPermission(message.character, guild_rank_permissions::SetMotd))
		{
			WLOG("Character " << message.character << " may not set the message of the day of a guild");
			return;
		}

		owned->guild.SetMotd(message.motd);
		Store(owned->guild.GetId(), &IGuildDatabase::SetGuildMotd, owned->guild.GetId(), message.motd);
		Announce(*owned, guild_event::Motd, { message.motd });
	}

	void GuildService::OnSay(const SayInGuild& message)
	{
		const bool isOfficerChat = message.isOfficerChat != 0;
		const OwnedGuild* const owned = FindGuildOf(message.character);
		if (!owned || !owned->guild.HasPermission(message.character, isOfficerChat ? guild_rank_permissions::WriteOfficerChat : guild_rank_permissions::WriteGuildChat))
		{
			WLOG("Character " << message.character << " may not write to the " << (isOfficerChat ? "officer" : "guild") << " chat");
			return;
		}

		for (auto& [worker, recipients] : GetRecipients(*owned, isOfficerChat ? guild_rank_permissions::ReadOfficerChat : guild_rank_permissions::ReadGuildChat, 0))
		{
			m_bus.Send(Self, Endpoint::Worker(worker), GuildText{ message.character, message.isOfficerChat, message.text, recipients });
		}
	}

	void GuildService::OnCreate(const CreateGuild& message)
	{
		const auto online = m_online.find(message.character);
		if (online == m_online.end() || m_guildOf.contains(message.character) || m_founders.contains(message.character))
		{
			WLOG("Character " << message.character << " cannot found a guild while it is offline or in another one");
			return;
		}

		if (!m_names.insert(message.name).second)
		{
			WLOG("Character " << message.character << " cannot found the guild " << message.name << ": the name is taken");
			return;
		}
		m_founders.insert(message.character);

		const CharacterProfile& profile = online->second.profile;
		const GuildData data{ m_guildIds.GenerateId(), message.name, message.character, String(), GetDefaultGuildRanks(),
			{ { message.character, 0, profile.name, profile.level, profile.raceId, profile.classId } } };
		m_database.asyncRequestKeyed(DatabaseKey, [this, data](const bool success) { OnCreated(data, success); },
			&IGuildDatabase::CreateGuild, data.id, data.name, data.leaderGuid, data.ranks, data.members);
	}

	void GuildService::OnCreated(GuildData data, const bool success)
	{
		const uint64 founder = data.leaderGuid;
		m_founders.erase(founder);
		if (!success)
		{
			ELOG("Could not store the new guild " << data.name);
			m_names.erase(data.name);
			return;
		}

		ILOG("Character " << founder << " founded the guild " << data.name);
		const uint64 guildId = data.id;
		AddGuild(std::move(data));
		m_invitations.erase(founder);
		if (const auto online = m_online.find(founder); online != m_online.end())
		{
			SendMembership(founder, online->second);
			AddToWorker(m_guilds.at(guildId), online->second.worker);
		}
	}

	void GuildService::OnAskRoster(const uint64 character)
	{
		const OwnedGuild* const owned = FindGuildOf(character);
		if (!owned)
		{
			return;
		}

		GuildRoster roster{ character, owned->guild.GetMotd(), {}, {} };
		for (const GuildRank& rank : owned->guild.GetRanks())
		{
			roster.ranks.push_back({ rank.permissions, rank.name });
		}
		for (const GuildMember& member : owned->guild.GetMembers())
		{
			roster.members.push_back({ member.guid, static_cast<uint8>(m_online.contains(member.guid) ? 1 : 0), member.name, member.rank, member.level, member.classId, member.raceId });
		}
		SendTo(character, std::move(roster));
	}

	GuildFound GuildService::Find(const uint64 guildId) const
	{
		const auto it = m_guilds.find(guildId);
		return it != m_guilds.end() ? GuildFound{ 1, it->second.guild.GetName() } : GuildFound{};
	}

	void GuildService::OnServicesOpen()
	{
		for (const auto& [character, online] : m_online)
		{
			SendMembership(character, online);
		}
		for (const OwnedGuild& owned : std::views::values(m_guilds))
		{
			SendWorkersToAll(owned);
		}
	}

	void GuildService::OnOnline(const CharacterOnline& event)
	{
		OwnedGuild* const owned = FindGuildOf(event.character);
		const auto [online, isNew] = m_online.try_emplace(event.character);
		const WorkerId previousWorker = online->second.worker;

		// The other members do not care about the session, so isAnnounced stays.
		online->second.worker = event.worker;
		online->second.session = event.session;
		online->second.profile = event.profile;
		if (event.isReturning && isNew)
		{
			// The workers are told when everybody is known.
			if (owned)
			{
				owned->guild.SetLevel(event.character, event.profile.level);
				++owned->workers[event.worker];
			}
			return;
		}
		SendMembership(event.character, online->second);

		if (owned)
		{
			owned->guild.SetLevel(event.character, event.profile.level);
			if (!isNew && previousWorker != event.worker)
			{
				RemoveFromWorker(*owned, previousWorker);
			}
			if (isNew || previousWorker != event.worker)
			{
				AddToWorker(*owned, event.worker);
			}
			else
			{
				SendWorkers(*owned, event.worker);
			}
		}
	}

	void GuildService::OnInWorld(const CharacterInWorld& event)
	{
		const auto online = m_online.find(event.character);
		if (online == m_online.end() || online->second.isAnnounced)
		{
			return;
		}

		online->second.isAnnounced = true;
		if (const OwnedGuild* const owned = FindGuildOf(event.character); owned && !event.isReturning)
		{
			Announce(*owned, guild_event::LoggedIn, { online->second.profile.name }, event.character);
		}
	}

	void GuildService::OnOffline(const CharacterOffline& event)
	{
		const auto it = m_online.find(event.character);
		if (it == m_online.end() || it->second.worker != event.worker || it->second.session != event.session)
		{
			return;
		}

		// An invitation is for the character as long as it plays.
		m_invitations.erase(event.character);
		const OnlineCharacter online = std::move(it->second);
		m_online.erase(it);

		if (OwnedGuild* const owned = FindGuildOf(event.character))
		{
			RemoveFromWorker(*owned, online.worker);
			if (online.isAnnounced)
			{
				Announce(*owned, guild_event::LoggedOut, { online.profile.name });
			}
		}
	}

	void GuildService::OnLevelChanged(const CharacterLevelChanged& event)
	{
		if (const auto online = m_online.find(event.character); online != m_online.end())
		{
			online->second.profile.level = event.level;
		}

		if (OwnedGuild* const owned = FindGuildOf(event.character))
		{
			owned->guild.SetLevel(event.character, event.level);
		}
	}

	void GuildService::OnRenamed(const CharacterRenamed& event)
	{
		OwnedGuild* const owned = FindGuildOf(event.character);
		if (!owned)
		{
			return;
		}

		owned->guild.SetName(event.character, event.name);
		for (const GuildMember& member : owned->guild.GetMembers())
		{
			if (m_online.contains(member.guid))
			{
				OnAskRoster(member.guid);
			}
		}
	}

	void GuildService::OnDeleted(const uint64 character)
	{
		OwnedGuild* const owned = FindGuildOf(character);
		if (!owned)
		{
			return;
		}

		// A guild cannot exist without its leader.
		if (owned->guild.GetLeader() == character)
		{
			Disband(owned->guild.GetId());
			return;
		}

		const String name = owned->guild.FindMember(character)->name;
		RemoveMember(*owned, character);
		Announce(*owned, guild_event::Left, { name });
	}

	void GuildService::AddGuild(GuildData data)
	{
		GuildChanged changed{ data.id, {} };
		for (const GuildMember& member : data.members)
		{
			m_guildOf[member.guid] = data.id;
			changed.characters.push_back(member.guid);
		}

		m_guilds.emplace(data.id, OwnedGuild{ Guild(std::move(data)), {} });
		m_bus.Publish(Self, std::move(changed));
	}

	void GuildService::Disband(const uint64 guildId)
	{
		const auto it = m_guilds.find(guildId);
		ASSERT(it != m_guilds.end());
		Announce(it->second, guild_event::Disbanded, {});

		const OwnedGuild disbanded = std::move(it->second);
		m_guilds.erase(it);
		m_names.erase(disbanded.guild.GetName());
		std::erase_if(m_invitations, [guildId](const auto& entry) { return entry.second.guild == guildId; });

		GuildChanged changed;
		for (const GuildMember& member : disbanded.guild.GetMembers())
		{
			m_guildOf.erase(member.guid);
			changed.characters.push_back(member.guid);
			if (const auto online = m_online.find(member.guid); online != m_online.end())
			{
				SendMembership(member.guid, online->second);
			}
		}
		m_bus.Publish(Self, std::move(changed));

		Store(guildId, &IGuildDatabase::DisbandGuild, guildId);
	}

	void GuildService::RemoveMember(OwnedGuild& owned, const uint64 character)
	{
		owned.guild.Remove(character);
		m_guildOf.erase(character);
		Store(owned.guild.GetId(), &IGuildDatabase::RemoveGuildMember, owned.guild.GetId(), character);
		m_bus.Publish(Self, GuildChanged{ 0, { character } });

		if (const auto online = m_online.find(character); online != m_online.end())
		{
			SendMembership(character, online->second);
			RemoveFromWorker(owned, online->second.worker);
		}
	}

	GuildService::OwnedGuild* GuildService::FindGuildOf(const uint64 character)
	{
		const auto guild = m_guildOf.find(character);
		return guild != m_guildOf.end() ? &m_guilds.at(guild->second) : nullptr;
	}

	GuildService::OwnedGuild* GuildService::RequireGuildOf(const uint64 character, const game::guild_command::Type command)
	{
		OwnedGuild* const owned = FindGuildOf(character);
		if (!owned)
		{
			SendResult(character, command, result::NotInGuild);
		}
		return owned;
	}

	void GuildService::AddToWorker(OwnedGuild& owned, const WorkerId worker)
	{
		if (++owned.workers[worker] == 1)
		{
			SendWorkersToAll(owned);
		}
		else
		{
			// The worker forgets them with its last member, who may have left while this one came.
			SendWorkers(owned, worker);
		}
	}

	void GuildService::RemoveFromWorker(OwnedGuild& owned, const WorkerId worker)
	{
		if (--owned.workers.at(worker) == 0)
		{
			owned.workers.erase(worker);
			SendWorkersToAll(owned);
		}
	}

	void GuildService::SendWorkers(const OwnedGuild& owned, const WorkerId receiver)
	{
		GuildWorkers message{ owned.guild.GetId(), {} };
		for (const auto& [worker, members] : owned.workers)
		{
			message.workers.push_back(worker);
		}
		m_bus.Send(Self, Endpoint::Worker(receiver), std::move(message));
	}

	void GuildService::SendWorkersToAll(const OwnedGuild& owned)
	{
		for (const auto& [worker, members] : owned.workers)
		{
			SendWorkers(owned, worker);
		}
	}

	void GuildService::SendMembership(const uint64 character, const OnlineCharacter& online)
	{
		const auto guild = m_guildOf.find(character);
		m_bus.Send(Self, Endpoint::Worker(online.worker), GuildMembership{ character, online.session, guild != m_guildOf.end() ? guild->second : 0 });
	}

	void GuildService::SendResult(const uint64 character, const game::guild_command::Type command, const game::guild_command_result::Type result, const String& name)
	{
		SendTo(character, GuildResult{ character, static_cast<uint8>(command), static_cast<uint8>(result), name });
	}

	void GuildService::Announce(const OwnedGuild& owned, const GuildEvent event, const std::vector<String>& arguments, const uint64 except)
	{
		for (auto& [worker, recipients] : GetRecipients(owned, 0, except))
		{
			m_bus.Send(Self, Endpoint::Worker(worker), GuildEventOccurred{ static_cast<uint8>(event), arguments, recipients });
		}
	}

	std::map<WorkerId, std::vector<uint64>> GuildService::GetRecipients(const OwnedGuild& owned, const uint32 permission, const uint64 except) const
	{
		std::map<WorkerId, std::vector<uint64>> recipients;
		for (const GuildMember& member : owned.guild.GetMembers())
		{
			const auto online = m_online.find(member.guid);
			if (online != m_online.end() && member.guid != except && (permission == 0 || owned.guild.RankHasPermission(member.rank, permission)))
			{
				recipients[online->second.worker].push_back(member.guid);
			}
		}
		return recipients;
	}

	template<class... Parameters, class... Arguments>
	void GuildService::Store(const uint64 guildId, void(IGuildDatabase::*method)(Parameters...), Arguments&&... arguments)
	{
		m_database.asyncRequestKeyed(DatabaseKey, [guildId](const bool success)
		{
			if (!success)
			{
				ELOG("Could not store a change of guild " << guildId << ": it is lost when the realm restarts");
			}
		}, method, std::forward<Arguments>(arguments)...);
	}
}
