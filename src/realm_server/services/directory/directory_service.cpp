// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "directory_service.h"

#include <algorithm>

namespace mmo
{
	namespace
	{
		constexpr Endpoint Self = Endpoint::Service(ServiceId::Directory);
	}

	DirectoryService::DirectoryService(MessageBus& bus, CharacterRegistry::RaiseNumber raise, CharacterRegistry::FindNode findNode)
		: m_bus(bus)
		, m_accounts([&bus](const WorkerId worker, const uint64 connection, const AccountRegistry::Reason& reason)
		{
			bus.Send(Self, Endpoint::Worker(worker), KickSession{ connection, reason.has_value(), static_cast<uint8>(reason.value_or(auth::session_kick_reason::LoggedInElsewhere)) });
		})
		, m_claims(std::move(raise), std::move(findNode))
	{
		bus.Handle<CharacterEntered>(Self, [this](const Endpoint sender, const CharacterEntered& message) { OnEntered(sender.GetWorker(), message); });
		bus.Handle<CharactersReturned>(Self, [this](const Endpoint sender, const CharactersReturned& message) { OnReturned(sender.GetWorker(), message); });
		bus.Handle<CharacterLeft>(Self, [this](const Endpoint sender, const CharacterLeft& message) { OnLeft(sender.GetWorker(), message); });
		bus.Handle<CharacterReachedWorld>(Self, [this](const Endpoint sender, const CharacterReachedWorld& message) { OnReachedWorld(sender.GetWorker(), message); });
		bus.Handle<CharacterLeveled>(Self, [this](const Endpoint sender, const CharacterLeveled& message) { OnLeveled(sender.GetWorker(), message); });
		bus.Handle<DeleteCharacter>(Self, [this](Endpoint, const DeleteCharacter& message) { m_bus.Publish(Self, CharacterDeleted{ message.character }); });
		bus.Handle<RenameCharacter>(Self, [this](Endpoint, const RenameCharacter& message) { m_bus.Publish(Self, CharacterRenamed{ message.character, message.name }); });
		bus.Answer<FindCharacter>(Self, [this](Endpoint, const FindCharacter& request, const std::function<void(CharacterFound)>& answer) { answer(Find(request.name)); });
		bus.Answer<NameCharacters>(Self, [this](Endpoint, const NameCharacters& request, const std::function<void(CharactersNamed)>& answer)
		{
			CharactersNamed named;
			for (const uint64 character : request.characters)
			{
				const auto it = m_characters.find(character);
				named.names.push_back(it != m_characters.end() ? it->second.sessions.back().profile.name : String());
			}
			answer(std::move(named));
		});
		bus.Handle<NotifyMail>(Self, [this](Endpoint, const NotifyMail& message)
		{
			if (const CharacterFound found = Find(message.character); found.isOnline)
			{
				m_bus.Send(Self, Endpoint::Worker(found.worker), MailArrived{ message.character });
			}
		});

		bus.Answer<OpenSession>(Self, [this](const Endpoint sender, const OpenSession& request, const std::function<void(SessionOpened)>& answer)
		{
			m_accounts.Open(request.account, sender.GetWorker(), request.connection, request.verification, [answer](const bool isOpen) { answer({ isOpen }); });
		});
		bus.Handle<SessionsReturned>(Self, [this](const Endpoint sender, const SessionsReturned& message)
		{
			for (const OpenSession& session : message.sessions)
			{
				m_accounts.Return(session.account, sender.GetWorker(), session.connection);
			}
		});
		bus.Handle<CloseSession>(Self, [this](const Endpoint sender, const CloseSession& message) { m_accounts.Close(message.account, sender.GetWorker(), message.connection); });
		bus.Answer<CloseAccount>(Self, [this](Endpoint, const CloseAccount& request, const std::function<void(AccountClosed)>& answer)
		{
			m_accounts.CloseForGood(request.account, [answer]() { answer({}); });
		});
		bus.Handle<KickAccount>(Self, [this](Endpoint, const KickAccount& message)
		{
			const AccountRegistry::Reason reason = message.hasReason ? std::optional(static_cast<auth::SessionKickReason>(message.reason)) : std::nullopt;
			m_accounts.KickAll(message.account, reason);
			if (message.verifiedUpTo != 0)
			{
				m_accounts.RefuseVerified(message.account, message.verifiedUpTo, reason, m_bus.GetNow());
			}
		});

		bus.Handle<ClaimsReturned>(Self, [this](const Endpoint sender, const ClaimsReturned& message)
		{
			for (const ClaimsReturned::Entry& entry : message.claims)
			{
				m_claims.OnClaimReturned(entry.character, sender.GetWorker(), entry.claim, entry.session);
			}
		});
		m_claims.displaced.connect([&bus](const WorkerId worker, const uint64 character) { bus.Send(Self, Endpoint::Worker(worker), KickCharacter{ character }); });
		bus.Answer<ClaimCharacter>(Self, [this](const Endpoint sender, const ClaimCharacter& request, const std::function<void(CharacterClaimed)>& answer)
		{
			m_claims.Claim(request.character, sender.GetWorker(), request.claim, [answer](const std::optional<uint64> session) { answer({ session.has_value(), session.value_or(0) }); });
		});
		bus.Handle<ReleaseCharacter>(Self, [this](const Endpoint sender, const ReleaseCharacter& message)
		{
			const std::optional<CharacterRegistry::Keeper> keeper = message.keeper != 0 ? std::optional(CharacterRegistry::Keeper{ message.keeper, message.link }) : std::nullopt;
			m_claims.Release(message.character, sender.GetWorker(), message.claim, keeper);
		});
	}

	void DirectoryService::RemoveWorker(const WorkerId worker)
	{
		std::vector<CharacterLeft> lost;
		for (const auto& [id, character] : m_characters)
		{
			for (const Session& session : character.sessions)
			{
				if (session.worker == worker)
				{
					lost.push_back({ id, session.session });
				}
			}
		}

		for (const CharacterLeft& left : lost)
		{
			OnLeft(worker, left);
		}
		m_bus.Publish(Self, WorkerGone{ worker });

		m_claims.RemoveWorker(worker);

		// Last, because a login that waited goes on now.
		m_accounts.RemoveWorker(worker);
	}

	void DirectoryService::OnEntered(const WorkerId worker, const CharacterEntered& message)
	{
		AddSession(message.character, { worker, message.session, message.profile, false }, false);
	}

	void DirectoryService::OnReturned(const WorkerId worker, const CharactersReturned& message)
	{
		for (const CharactersReturned::Entry& entry : message.characters)
		{
			AddSession(entry.character, { worker, entry.session, entry.profile, entry.isInWorld }, true);
		}
	}

	void DirectoryService::AddSession(const uint64 characterId, Session session, const bool isReturning)
	{
		Character& character = m_characters[characterId];
		if (character.name != session.profile.name)
		{
			m_byName.erase(character.name);
			character.name = session.profile.name;
		}
		m_byName[character.name] = characterId;

		character.sessions.push_back(std::move(session));
		PublishOnline(characterId, character, isReturning);
	}

	void DirectoryService::OnLeft(const WorkerId worker, const CharacterLeft& message)
	{
		const auto it = m_characters.find(message.character);
		if (it == m_characters.end())
		{
			return;
		}

		std::vector<Session>& sessions = it->second.sessions;
		const auto left = FindSession(it->second, worker, message.session);
		if (left == sessions.end())
		{
			return;
		}

		const bool wasCurrent = left == std::prev(sessions.end());
		sessions.erase(left);
		m_bus.Publish(Self, CharacterOffline{ message.character, worker, message.session });

		if (sessions.empty())
		{
			m_byName.erase(it->second.name);
			m_characters.erase(it);
		}
		else if (wasCurrent)
		{
			PublishOnline(message.character, it->second);
		}
	}

	void DirectoryService::OnReachedWorld(const WorkerId worker, const CharacterReachedWorld& message)
	{
		const auto it = m_characters.find(message.character);
		if (it == m_characters.end())
		{
			return;
		}

		const auto session = FindSession(it->second, worker, message.session);
		if (session == it->second.sessions.end() || session->isInWorld)
		{
			return;
		}

		session->isInWorld = true;
		if (session == std::prev(it->second.sessions.end()))
		{
			m_bus.Publish(Self, CharacterInWorld{ message.character, worker, message.session });
		}
	}

	void DirectoryService::OnLeveled(const WorkerId worker, const CharacterLeveled& message)
	{
		const auto it = m_characters.find(message.character);
		if (it == m_characters.end())
		{
			return;
		}

		const auto session = FindSession(it->second, worker, message.session);
		if (session == it->second.sessions.end())
		{
			return;
		}

		session->profile.level = message.level;
		if (session == std::prev(it->second.sessions.end()))
		{
			m_bus.Publish(Self, CharacterLevelChanged{ message.character, message.level });
		}
	}

	CharacterFound DirectoryService::Find(const String& name) const
	{
		const auto it = m_byName.find(name);
		return it != m_byName.end() ? Find(it->second) : CharacterFound{};
	}

	CharacterFound DirectoryService::Find(const uint64 characterId) const
	{
		const auto it = m_characters.find(characterId);
		return it != m_characters.end() ? CharacterFound{ true, characterId, it->second.sessions.back().worker } : CharacterFound{};
	}

	void DirectoryService::PublishOnline(const uint64 characterId, const Character& character, const bool isReturning)
	{
		const Session& session = character.sessions.back();
		m_bus.Publish(Self, CharacterOnline{ characterId, session.worker, session.session, session.profile, isReturning });
		if (session.isInWorld)
		{
			m_bus.Publish(Self, CharacterInWorld{ characterId, session.worker, session.session, isReturning });
		}
	}

	std::vector<DirectoryService::Session>::iterator DirectoryService::FindSession(Character& character, const WorkerId worker, const uint64 session)
	{
		return std::find_if(character.sessions.begin(), character.sessions.end(),
			[&](const Session& candidate) { return candidate.worker == worker && candidate.session == session; });
	}
}
