// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"

#include "client_data/project.h"
#include "frame_ui/frame_sound_queue.h"

#include <map>

namespace mmo
{
	class SoundEntryPlayer;

	/// @brief Plays the sounds of the user interface: hovers, clicks, windows, drag and drop, pings.
	///
	/// Every sound is an entry of the sound catalog whose name starts with "UI_": UI_BUTTON_CLICK for the
	/// click on a frame with the sound set "Button", UI_FRIEND_ONLINE for the sound "FRIEND_ONLINE". What
	/// has no entry is silent. Sounds are collected and played once per frame, see FrameSoundQueue.
	class UiSounds final : public NonCopyable
	{
	public:
		/// @brief Gets the singleton instance.
		static UiSounds& Get();

	public:
		/// @brief Initializes the service with its dependencies. Passing nullptrs disables it.
		void Initialize(SoundEntryPlayer* player, const proto_client::SoundManager* sounds);

		/// @brief Adds an event reported by a frame, see FrameManager::FrameSound.
		void OnFrameSound(const String& soundSet, FrameSoundEvent event);

		/// @brief Adds a sound by its name without the "UI_", e.g. "FRIEND_ONLINE".
		void Play(const String& name);

		/// @brief Plays what was collected since the last call. Called once per frame.
		/// @param now Current time in milliseconds.
		void Update(GameTime now);

	private:
		UiSounds();

	private:
		SoundEntryPlayer* m_player = nullptr;

		/// Ids of the sound catalog entries by their name without the "UI_".
		std::map<String, uint32> m_soundIds;

		FrameSoundQueue m_queue;
	};
}
