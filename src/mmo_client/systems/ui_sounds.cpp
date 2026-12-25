// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "ui_sounds.h"

#include "game_client/sound_entry_player.h"

namespace mmo
{
	namespace
	{
		/// Prefix of the catalog entries that belong to the user interface.
		const String s_entryPrefix = "UI_";
	}

	UiSounds& UiSounds::Get()
	{
		static UiSounds s_instance;
		return s_instance;
	}

	UiSounds::UiSounds()
		: m_queue([this](const String& name) { return m_soundIds.contains(name); })
	{
	}

	void UiSounds::Initialize(SoundEntryPlayer* player, const proto_client::SoundManager* sounds)
	{
		m_player = player;
		m_soundIds.clear();
		m_queue.Clear();

		if (!sounds)
		{
			return;
		}

		for (const auto& entry : sounds->getTemplates().entry())
		{
			if (entry.name().starts_with(s_entryPrefix))
			{
				m_soundIds.emplace(entry.name().substr(s_entryPrefix.size()), entry.id());
			}
		}
	}

	void UiSounds::OnFrameSound(const String& soundSet, const FrameSoundEvent event)
	{
		m_queue.Push(soundSet, event);
	}

	void UiSounds::Play(const String& name)
	{
		m_queue.PushNamed(name);
	}

	void UiSounds::Update(const GameTime now)
	{
		for (const String& name : m_queue.Flush(now))
		{
			if (m_player)
			{
				m_player->PlayEntry(m_soundIds.at(name));
			}
		}
	}
}
