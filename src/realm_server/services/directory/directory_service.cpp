// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "directory_service.h"

#include <algorithm>

namespace mmo
{
	namespace
	{
		constexpr Endpoint Self = Endpoint::Service(ServiceId::Directory);
	}

	DirectoryService::DirectoryService(MessageBus& bus)
		: m_bus(bus)
	{
		bus.Handle<CharacterEntered>(Self, [this](const Endpoint sender, const CharacterEntered& message) { OnEntered(sender.GetWorker(), message); });
		bus.Handle<CharacterLeft>(Self, [this](const Endpoint sender, const CharacterLeft& message) { OnLeft(sender.GetWorker(), message); });
		bus.Handle<CharacterReachedWorld>(Self, [this](const Endpoint sender, const CharacterReachedWorld& message) { OnReachedWorld(sender.GetWorker(), message); });
		bus.Handle<CharacterLeveled>(Self, [this](const Endpoint sender, const CharacterLeveled& message) { OnLeveled(sender.GetWorker(), message); });
		bus.Handle<DeleteCharacter>(Self, [this](Endpoint, const DeleteCharacter& message) { m_bus.Publish(Self, CharacterDeleted{ message.character }); });
		bus.Answer<FindCharacter>(Self, [this](Endpoint, const FindCharacter& request, const std::function<void(CharacterFound)>& answer) { answer(Find(request.name)); });
	}

	void DirectoryService::OnEntered(const WorkerId worker, const CharacterEntered& message)
	{
		Character& character = m_characters[message.character];
		if (character.name != message.profile.name)
		{
			m_byName.erase(character.name);
			character.name = message.profile.name;
		}
		m_byName[character.name] = message.character;

		character.sessions.push_back({ worker, message.session, message.profile, false });
		PublishOnline(message.character, character);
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
		if (it == m_byName.end())
		{
			return {};
		}

		return { true, it->second, m_characters.at(it->second).sessions.back().worker };
	}

	void DirectoryService::PublishOnline(const uint64 characterId, const Character& character)
	{
		const Session& session = character.sessions.back();
		m_bus.Publish(Self, CharacterOnline{ characterId, session.worker, session.session, session.profile });
		if (session.isInWorld)
		{
			m_bus.Publish(Self, CharacterInWorld{ characterId, session.worker, session.session });
		}
	}

	std::vector<DirectoryService::Session>::iterator DirectoryService::FindSession(Character& character, const WorkerId worker, const uint64 session)
	{
		return std::find_if(character.sessions.begin(), character.sessions.end(),
			[&](const Session& candidate) { return candidate.worker == worker && candidate.session == session; });
	}
}
