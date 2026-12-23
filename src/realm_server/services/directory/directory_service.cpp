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
		bus.Answer<FindCharacter>(Self, [this](Endpoint, const FindCharacter& request, const std::function<void(CharacterFound)>& answer) { answer(Find(request.name)); });
	}

	void DirectoryService::OnEntered(const WorkerId worker, const CharacterEntered& message)
	{
		Character& character = m_characters[message.character];
		if (character.name != message.name)
		{
			m_byName.erase(character.name);
			character.name = message.name;
		}
		m_byName[message.name] = message.character;

		character.sessions.push_back({ worker, message.session });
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
		const auto left = std::find_if(sessions.begin(), sessions.end(),
			[&](const Session& session) { return session.worker == worker && session.session == message.session; });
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
		m_bus.Publish(Self, CharacterOnline{ characterId, session.worker, session.session, character.name });
	}
}
