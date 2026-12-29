#pragma once
#include <unordered_map>

#ifdef MMO_WITH_FMOD

#include "shared/audio/audio.h"

#include <fmod.hpp>
#include <fmod_errors.h>

#include <deque>
#include <optional>
#include <utility>
#include <vector>

namespace mmo
{
	static const int32 MaximumSoundChannels = 64;
	static const float DopperScale = 1.0f;
	static const float DistanceFactor = 1.0f;
	static const float RolloffScale = 0.5f;

	
	class FMODSoundInstance final : public ISoundInstance
	{
	public:
		FMODSoundInstance();
		FMODSoundInstance(FMODSoundInstance&& other)
			: m_fileName(std::move(other.m_fileName))
			, m_Type(other.m_Type)
			, m_Sound(other.m_Sound)
			, m_stream(std::move(other.m_stream))
		{
			other.m_Type = SoundType::Invalid;
			other.m_Sound = nullptr;
		}
		~FMODSoundInstance() override;

	public:
		void Clear() override;

		void SetFileName(String fileName) { m_fileName = std::move(fileName); }

		const String& GetFileName() const { return m_fileName; }

		void SetStream(std::unique_ptr<std::istream> stream){ m_stream = std::move(stream); }

		std::istream* GetStream() const { return m_stream.get(); }

		SoundType GetType() const override;

		void SetType(SoundType type) override;

		void SetFMODSound(FMOD::Sound *sound);

		FMOD::Sound* GetFMODSound();

	private:
		String m_fileName;
		SoundType m_Type;
		FMOD::Sound *m_Sound;
		std::unique_ptr<std::istream> m_stream;
	};

	
	/// A channel handed out to a caller, from the request to play until the sound ends or is stopped.
	/// A sound whose file still loads has no FMOD channel yet: the instance keeps what the caller sets in the
	/// meantime and applies it when FMODAudio starts the sound.
	class FMODChannelInstance final : public IChannelInstance
	{
	public:
		FMODChannelInstance() = default;
		~FMODChannelInstance() override;

	public:
		/// Forgets everything. Does not stop what plays, see Stop.
		void Clear() override;

	public:
		/// @brief Takes the channel for a sound, which plays once Start is called. Drops all earlier settings.
		void Reserve(SoundIndex sound, SoundCategory category, float priority, uint64_t time);

		/// @brief Starts the sound the channel was reserved for, with everything set since.
		/// @return The error if FMOD cannot play the sound. The channel then still waits.
		FMOD_RESULT Start(FMOD::System& system, FMOD::Sound* sound, bool is3D, FMOD::ChannelGroup* group);

		/// @brief Stops the sound, or keeps it from starting, and frees the channel.
		void Stop();

		/// Whether the channel is reserved for a sound that has not started.
		bool IsWaiting() const { return m_isWaiting; }

		/// Whether the channel plays a sound or waits for one.
		bool IsInUse() const;

		float GetPriority() const { return m_priority; }
		uint64_t GetLastPlayTime() const { return m_lastPlayTime; }
		SoundIndex GetSoundIndex() const { return m_soundIndex; }
		SoundCategory GetCategory() const { return m_category; }

		/// The FMOD channel, or nullptr while the channel is free or waits.
		FMOD::Channel* GetFMODChannel() const { return m_channel; }

		void SetPitch(float value) override;
		float GetPitch() const override;

		void SetVolume(float volume) override;
		float GetVolume() const override;

		void SetPlaybackPosition(float seconds) override;

		void Set3DSpread(float degrees) override;

		/// @brief Sets the position in the world.
		void SetWorldPosition(const Vector3& position);

		/// @brief Sets the position relative to the listener, in listener space, and keeps the sound there.
		void SetListenerRelativePosition(const Vector3& position);

		void SetMinMaxDistance(float minDistance, float maxDistance);

		/// @brief See IAudio::FadeChannel.
		void Fade(float from, float to, float seconds, bool stopWhenDone);

	private:
		struct FadeSettings
		{
			float from;
			float to;
			float seconds;
			bool stopWhenDone;
		};

		void ApplyPosition();
		void ApplyMinMaxDistance();
		void ApplyPlaybackPosition();
		void ApplyFade();

	private:
		FMOD::Channel* m_channel = nullptr;
		bool m_isWaiting = false;
		SoundIndex m_soundIndex = InvalidSound;
		SoundCategory m_category = SoundCategory::SoundEffects;
		float m_priority = 0.0f;
		uint64_t m_lastPlayTime = 0;

		// Settings which Start applies. Those not set keep FMOD's default.
		float m_volume = 1.0f;
		float m_pitch = 1.0f;
		std::optional<float> m_spread;
		std::optional<float> m_playbackPosition;
		std::optional<Vector3> m_position;
		bool m_isListenerRelative = false;
		std::optional<std::pair<float, float>> m_minMaxDistance;
		std::optional<FadeSettings> m_fade;
	};

	
	class FMODAudio final : public IAudio
	{
	public:
		/// @param useDevice False mixes in real time without an audio device, for tests.
		explicit FMODAudio(bool useDevice = true);
		~FMODAudio() override;

	public:
		void Create() override;

		void Destroy() override;

		void Update(const Vector3& listenerPosition, float time) override;

		/// @copydoc IAudio::SetListenerOrientation
		void SetListenerOrientation(const Vector3& forward, const Vector3& up) override;

		SoundIndex CreateSound(const String &fileName) override;

		SoundIndex CreateStream(const String &fileName) override;

		SoundIndex CreateLoopedSound(const String &fileName) override;

		SoundIndex CreateLoopedStream(const String &fileName) override;

		SoundIndex CreateLoopedStream3D(const String& fileName) override;

		SoundIndex CreateSound(const String &fileName, SoundType type) override;

		void PlaySound(SoundIndex sound, ChannelIndex *channelIndex, float priority = 1.0f, SoundCategory category = SoundCategory::SoundEffects) override;

		void PlaySound3D(SoundIndex sound, ChannelIndex *channelIndex, const Vector3& position, float minDistance, float maxDistance, float priority = 1.0f, SoundCategory category = SoundCategory::SoundEffects) override;

		void StopSound(ChannelIndex *channelIndex) override;

		void FadeChannel(ChannelIndex channelIndex, float from, float to, float seconds, bool stopWhenDone) override;

		void StopAllSounds() override;

		SoundIndex FindSound(const String &fileName, SoundType type) override;

		void Set3DMinMaxDistance(ChannelIndex channelIndex, float minDistance, float maxDistance) override;

		void Set3DPosition(ChannelIndex channelIndex, const Vector3& position) override;

		/// @copydoc IAudio::Set3DListenerRelativePosition
		void Set3DListenerRelativePosition(ChannelIndex channelIndex, const Vector3& offset) override;

		float GetSoundLength(SoundIndex sound) override;

		bool IsSoundLoading(SoundIndex sound) override;

		ISoundInstance *GetSoundInstance(SoundIndex sound) override;

		IChannelInstance *GetChannelInstance(ChannelIndex channel) override;

		void SetMasterVolume(float volume) override;

		void SetMasterMuted(bool muted) override;

		void SetCategoryVolume(SoundCategory category, float volume) override;

		void SetCategoryMuted(SoundCategory category, bool muted) override;

		void SetLowPassCutoff(float cutoffHz) override;

	private:

		typedef std::deque<FMODSoundInstance> SoundInstanceVector;
		typedef SoundInstanceVector::iterator SoundInstanceVectorItr;

		SoundIndex m_nextSoundInstanceIndex;
		FMOD::System *m_system;
		bool m_useDevice;
		Vector3	m_prevListenerPosition;
		Vector3 m_listenerForward = Vector3::NegativeUnitZ;
		Vector3 m_listenerUp = Vector3::UnitY;
		SoundInstanceVector m_soundInstanceVector;
		FMODChannelInstance m_channelArray[MaximumSoundChannels];
		ChannelIndex m_lastFreeChannel = MaximumSoundChannels - 1;

		FMOD::ChannelGroup *m_masterGroup = nullptr;
		FMOD::ChannelGroup *m_categoryGroups[static_cast<size_t>(SoundCategory::Count_)] = {};

		/// Low-pass DSP on the master group, created lazily the first time a cutoff is requested
		/// and removed again when the cutoff returns to zero, so dry playback runs through no
		/// extra DSP at all.
		FMOD::DSP *m_lowPassDsp = nullptr;

		/// Last applied cutoff in Hz. 0 means no filter.
		float m_lowPassCutoffHz = 0.0f;

		float m_masterVolume = 1.0f;
		bool m_masterMuted = false;
		float m_categoryVolumes[static_cast<size_t>(SoundCategory::Count_)] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
		bool m_categoryMuted[static_cast<size_t>(SoundCategory::Count_)] = {};

		void IncrementNextSoundInstanceIndex();

		/// @brief Starts the sound a channel was reserved for. Frees the channel if it cannot be played.
		bool StartChannel(FMODChannelInstance& channel);

		/// @brief Whether the file of the channel's sound is still being opened.
		bool IsChannelLoading(const FMODChannelInstance& channel);

		void PlaySoundInternal(SoundIndex sound, ChannelIndex *channelIndex, float priority, SoundCategory category, const Vector3* position, float minDistance, float maxDistance);

		static FMOD_RESULT F_CALL FMODFileOpenCallback(const char *name, unsigned int *filesize, void **handle, void *userdata);
		static FMOD_RESULT F_CALL FMODFileCloseCallback(void *handle, void *userdata);
		static FMOD_RESULT F_CALL FMODFileReadCallback(void *handle, void *buffer, unsigned int sizebytes, unsigned int *bytesread, void *userdata);
		static FMOD_RESULT F_CALL FMODFileSeekCallback(void *handle, unsigned int pos, void *userdata);

	private:
		ChannelIndex FindAvailableChannel(float priority);

		uint64_t m_currentTime; // For tracking playing times

	private:
		struct SoundCacheEntry
		{
			SoundIndex soundIndex;
			uint64_t lastUsedTime;
		};

		std::unordered_map<String, SoundCacheEntry> m_soundCache;
		std::vector<SoundIndex> m_freeSoundIndices;

		SoundIndex AllocateSoundIndex();
		void ReleaseSoundIndex(SoundIndex index);

		void CleanupUnusedSounds(bool forceCleanup = false);
		uint64_t m_lastCleanupTime;
		static const uint64_t CleanupInterval = 1000; // Cleanup every 1000 updates
	};
}

#endif

