// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <algorithm>
#include <map>
#include <set>
#include <vector>

#include "audio/audio.h"

namespace mmo
{
	/// @brief Fake channel instance which simply records the pitch and volume set on it.
	class FakeChannelInstance final : public IChannelInstance
	{
	public:
		void Clear() override
		{
		}

		void SetPitch(const float value) override
		{
			m_pitch = value;
		}

		float GetPitch() const override
		{
			return m_pitch;
		}

		void SetVolume(const float volume) override
		{
			m_volume = volume;
		}

		float GetVolume() const override
		{
			return m_volume;
		}

		void SetPlaybackPosition(const float seconds) override
		{
			m_playbackPosition = seconds;
		}

		float GetPlaybackPosition() const
		{
			return m_playbackPosition;
		}

		void Set3DSpread(const float degrees) override
		{
			m_spread = degrees;
		}

		float GetSpread() const
		{
			return m_spread;
		}

	private:
		float m_pitch = 1.0f;
		float m_volume = 1.0f;
		float m_playbackPosition = 0.0f;
		float m_spread = 0.0f;
	};

	/// @brief Headless IAudio double: hands out incrementing sound / channel indices and
	///	records which channels were started and stopped, and which files were played.
	class FakeAudio final : public IAudio
	{
	public:
		/// Channels handed out by PlaySound / PlaySound3D, in order.
		std::vector<ChannelIndex> startedChannels;

		/// Channels passed to StopSound.
		std::set<ChannelIndex> stoppedChannels;

		/// File names behind every played sound index, in order.
		std::vector<String> playedFiles;

		/// Length in seconds reported by GetSoundLength for every sound index.
		float soundLength = 0.0f;

		/// Number of GetSoundLength calls. Each of them waits for the file of its sound.
		int lengthQueries = 0;

		/// File names of all created sounds, in order. Each of them opens its file.
		std::vector<String> createdFiles;

		void Create() override
		{
		}

		void Destroy() override
		{
		}

		void Update(const Vector3&, float) override
		{
		}

		SoundIndex CreateSound(const String& fileName) override
		{
			const SoundIndex index = m_nextSound++;
			m_files[index] = fileName;
			createdFiles.push_back(fileName);
			return index;
		}

		SoundIndex CreateStream(const String& fileName) override
		{
			return CreateSound(fileName);
		}

		SoundIndex CreateLoopedSound(const String& fileName) override
		{
			return CreateSound(fileName);
		}

		SoundIndex CreateLoopedStream(const String& fileName) override
		{
			return CreateSound(fileName);
		}

		SoundIndex CreateLoopedStream3D(const String& fileName) override
		{
			return CreateSound(fileName);
		}

		SoundIndex CreateSound(const String& fileName, SoundType) override
		{
			return CreateSound(fileName);
		}

		void PlaySound(const SoundIndex sound, ChannelIndex* channelIndex, const float priority, SoundCategory) override
		{
			Start(sound, channelIndex, priority);
		}

		void PlaySound3D(const SoundIndex sound, ChannelIndex* channelIndex, const Vector3& position, float, float, const float priority, SoundCategory) override
		{
			Start(sound, channelIndex, priority);
			if (channelIndex)
			{
				channelPositions[*channelIndex] = position;
			}
		}

		void StopSound(ChannelIndex* channelIndex) override
		{
			if (channelIndex && *channelIndex != InvalidChannel)
			{
				stoppedChannels.insert(*channelIndex);
				*channelIndex = InvalidChannel;
			}
		}

		/// @brief A fade requested from the mixer.
		struct Fade
		{
			ChannelIndex channel;
			float from;
			float to;
			float seconds;
			bool stopWhenDone;
		};

		/// Fades requested by FadeChannel, in order.
		std::vector<Fade> fades;

		void FadeChannel(const ChannelIndex channel, const float from, const float to, const float seconds, const bool stopWhenDone) override
		{
			fades.push_back({ channel, from, to, seconds, stopWhenDone });
		}

		void StopAllSounds() override
		{
		}

		SoundIndex FindSound(const String&, SoundType) override
		{
			return InvalidSound;
		}

		void Set3DMinMaxDistance(ChannelIndex, float, float) override
		{
		}

		void Set3DPosition(ChannelIndex channelIndex, const Vector3& position) override
		{
			channelPositions[channelIndex] = position;
		}

		float GetSoundLength(SoundIndex) override
		{
			++lengthQueries;
			return soundLength;
		}

		/// Sound indices reported as still opening by IsSoundLoading.
		std::set<SoundIndex> loadingSounds;

		bool IsSoundLoading(const SoundIndex sound) override
		{
			return loadingSounds.count(sound) != 0;
		}

		/// @brief Index the next created sound gets, so a test can mark it loading beforehand.
		SoundIndex GetNextSoundIndex() const
		{
			return m_nextSound;
		}

		ISoundInstance* GetSoundInstance(SoundIndex) override
		{
			return nullptr;
		}

		IChannelInstance* GetChannelInstance(const ChannelIndex channel) override
		{
			return &m_channels[channel];
		}

		void SetMasterVolume(float) override
		{
		}

		void SetMasterMuted(bool) override
		{
		}

		void SetCategoryVolume(SoundCategory, float) override
		{
		}

		void SetCategoryMuted(SoundCategory, bool) override
		{
		}

		void SetLowPassCutoff(const float cutoffHz) override
		{
			lowPassCutoffHz = cutoffHz;
		}

		void SetListenerOrientation(const Vector3& forward, const Vector3& up) override
		{
			listenerForward = forward;
			listenerUp = up;
		}

		/// @brief The listener forward direction last requested.
		Vector3 listenerForward { 0.0f, 0.0f, -1.0f };

		/// @brief The listener up direction last requested.
		Vector3 listenerUp { 0.0f, 1.0f, 0.0f };

		/// @brief The low-pass cutoff last requested, in Hz. 0 means the audio is dry.
		float lowPassCutoffHz = 0.0f;

		/// @brief Gets the volume last set on the given channel.
		float GetChannelVolume(const ChannelIndex channel)
		{
			return m_channels[channel].GetVolume();
		}

		/// @brief Gets the playback position last set on the given channel, in seconds.
		float GetChannelPlaybackPosition(const ChannelIndex channel)
		{
			return m_channels[channel].GetPlaybackPosition();
		}

		/// @brief Gets the 3D spread in degrees last set on the given channel.
		float GetChannelSpread(const ChannelIndex channel)
		{
			return m_channels[channel].GetSpread();
		}

		/// @brief World position each 3D channel was started at.
		std::map<ChannelIndex, Vector3> channelPositions;

		/// @brief Priority each channel was started with.
		std::map<ChannelIndex, float> channelPriorities;

		/// @brief Whether a sound created from the given file was played at least once.
		bool PlayedFile(const String& fileName) const
		{
			return std::find(playedFiles.begin(), playedFiles.end(), fileName) != playedFiles.end();
		}

	private:
		void Start(const SoundIndex sound, ChannelIndex* channelIndex, const float priority)
		{
			const auto it = m_files.find(sound);
			playedFiles.push_back(it == m_files.end() ? String() : it->second);

			const ChannelIndex channel = m_nextChannel++;
			startedChannels.push_back(channel);
			channelPriorities[channel] = priority;

			if (channelIndex)
			{
				*channelIndex = channel;
			}
		}

	private:
		SoundIndex m_nextSound = 0;
		ChannelIndex m_nextChannel = 0;
		std::map<SoundIndex, String> m_files;
		std::map<ChannelIndex, FakeChannelInstance> m_channels;
	};
}
