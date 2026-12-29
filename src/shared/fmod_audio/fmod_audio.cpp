
#include "fmod_audio.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <thread>
#include <unordered_set>

#ifdef MMO_WITH_FMOD

#include "assets/asset_registry.h"
#include "base/profiler.h"

#include "log/default_log_levels.h"

namespace mmo
{
	namespace
	{
		/// Encodes a sound instance pointer as the "file name" handed to FMOD. FMOD treats the name as a
			/// C string and, for FMOD_NONBLOCKING sounds, copies it for its loader thread, so a raw pointer
			/// cast would be cut off at its first zero byte. Hex text survives that copy.
			String EncodeInstanceName(const FMODSoundInstance* instance)
			{
				char buffer[32];
				std::snprintf(buffer, sizeof(buffer), "%llx", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(instance)));
				return buffer;
			}

			/// Whether a non-blocking sound is still opening, or seeking back to its start after a stop.
		/// Either way FMOD refuses to play it (FMOD_ERR_NOTREADY) until it is done.
		bool IsOpening(FMOD::Sound* sound)
		{
			FMOD_OPENSTATE state = FMOD_OPENSTATE_READY;
			if (!sound || sound->getOpenState(&state, nullptr, nullptr, nullptr) != FMOD_OK)
			{
				return false;
			}

			return state == FMOD_OPENSTATE_LOADING || state == FMOD_OPENSTATE_CONNECTING || state == FMOD_OPENSTATE_SETPOSITION;
		}

		bool Is3D(const SoundType type)
		{
			return type == SoundType::Sound3D || type == SoundType::SoundLooped3D || type == SoundType::StreamLooped3D;
		}

		/// Blocks until a non-blocking sound has opened. Only reached on shutdown and by callers that ask for
		/// the length of a sound without polling IsSoundLoading first.
		void WaitUntilOpened(FMOD::Sound* sound)
		{
			if (!IsOpening(sound))
			{
				return;
			}

			PROFILE_SCOPE("Audio: wait for stream open");
			while (IsOpening(sound))
			{
				std::this_thread::yield();
			}
		}
	}

	FMODSoundInstance::FMODSoundInstance()
	{
		Clear();
	}

	FMODSoundInstance::~FMODSoundInstance()
	{
		Clear();
	}

	void FMODSoundInstance::Clear()
	{
		m_Type = SoundType::Invalid;
		m_Sound = nullptr;
	}

	SoundType FMODSoundInstance::GetType() const
	{
		return m_Type;
	}

	void FMODSoundInstance::SetType(SoundType type)
	{
		m_Type = type;
	}

	void FMODSoundInstance::SetFMODSound(FMOD::Sound* sound)
	{
		m_Sound = sound;
	}

	FMOD::Sound* FMODSoundInstance::GetFMODSound()
	{
		return m_Sound;
	}


	FMODChannelInstance::~FMODChannelInstance()
	{
		Stop();
	}

	void FMODChannelInstance::Clear()
	{
		m_channel = nullptr;
		m_isWaiting = false;
		m_soundIndex = InvalidSound;
		m_category = SoundCategory::SoundEffects;
		m_priority = 0.0f;
		m_lastPlayTime = 0;

		m_volume = 1.0f;
		m_pitch = 1.0f;
		m_spread.reset();
		m_playbackPosition.reset();
		m_position.reset();
		m_isListenerRelative = false;
		m_minMaxDistance.reset();
		m_fade.reset();
	}

	void FMODChannelInstance::Reserve(const SoundIndex sound, const SoundCategory category, const float priority, const uint64_t time)
	{
		Clear();

		m_isWaiting = true;
		m_soundIndex = sound;
		m_category = category;
		m_priority = priority;
		m_lastPlayTime = time;
	}

	FMOD_RESULT FMODChannelInstance::Start(FMOD::System& system, FMOD::Sound* sound, const bool is3D, FMOD::ChannelGroup* group)
	{
		// Paused until everything is applied, so that nothing is heard at a wrong place or volume
		FMOD::Channel* channel = nullptr;
		if (const FMOD_RESULT result = system.playSound(sound, group, true, &channel); result != FMOD_OK)
		{
			return result;
		}

		m_channel = channel;
		m_isWaiting = false;

		channel->setVolume(m_volume);
		channel->setPitch(m_pitch);

		// For 3D sounds, set proper rolloff mode to ensure sounds beyond max distance are inaudible
		if (is3D)
		{
			channel->setMode(FMOD_3D | FMOD_3D_WORLDRELATIVE | FMOD_3D_LINEARSQUAREROLLOFF);
			channel->set3DLevel(1.0f);
			ApplyPosition();
			ApplyMinMaxDistance();
			if (m_spread)
			{
				channel->set3DSpread(*m_spread);
			}
		}

		ApplyPlaybackPosition();
		ApplyFade();

		channel->setPaused(false);
		return FMOD_OK;
	}

	void FMODChannelInstance::Stop()
	{
		if (m_channel)
		{
			// Fails for a channel that has ended by itself, which is fine
			m_channel->stop();
		}

		Clear();
	}

	bool FMODChannelInstance::IsInUse() const
	{
		if (m_isWaiting)
		{
			return true;
		}

		bool isPlaying = false;
		return m_channel && m_channel->isPlaying(&isPlaying) == FMOD_OK && isPlaying;
	}

	void FMODChannelInstance::SetPitch(const float value)
	{
		m_pitch = value;
		if (m_channel)
		{
			m_channel->setPitch(value);
		}
	}

	float FMODChannelInstance::GetPitch() const
	{
		float pitch = m_pitch;
		if (m_channel)
		{
			m_channel->getPitch(&pitch);
		}

		return pitch;
	}

	void FMODChannelInstance::SetVolume(const float volume)
	{
		m_volume = volume;
		if (m_channel)
		{
			m_channel->setVolume(volume);
		}
	}

	float FMODChannelInstance::GetVolume() const
	{
		float volume = m_volume;
		if (m_channel)
		{
			m_channel->getVolume(&volume);
		}

		return volume;
	}

	void FMODChannelInstance::SetPlaybackPosition(const float seconds)
	{
		m_playbackPosition = seconds;
		ApplyPlaybackPosition();
	}

	void FMODChannelInstance::Set3DSpread(const float degrees)
	{
		m_spread = degrees;
		if (m_channel)
		{
			m_channel->set3DSpread(degrees);
		}
	}

	void FMODChannelInstance::SetWorldPosition(const Vector3& position)
	{
		m_position = position;
		ApplyPosition();
	}

	void FMODChannelInstance::SetListenerRelativePosition(const Vector3& position)
	{
		m_position = position;
		m_isListenerRelative = true;
		ApplyPosition();
	}

	void FMODChannelInstance::SetMinMaxDistance(const float minDistance, const float maxDistance)
	{
		m_minMaxDistance = { minDistance, maxDistance };
		ApplyMinMaxDistance();
	}

	void FMODChannelInstance::Fade(const float from, const float to, const float seconds, const bool stopWhenDone)
	{
		m_fade = { from, to, seconds, stopWhenDone };
		ApplyFade();
	}

	void FMODChannelInstance::ApplyPosition()
	{
		if (!m_channel || !m_position)
		{
			return;
		}

		if (m_isListenerRelative)
		{
			FMOD_MODE mode = FMOD_DEFAULT;
			m_channel->getMode(&mode);
			m_channel->setMode((mode & ~FMOD_3D_WORLDRELATIVE) | FMOD_3D_HEADRELATIVE);
		}

		const FMOD_VECTOR position = { m_position->x, m_position->y, m_position->z };
		const FMOD_VECTOR velocity = { 0.0f, 0.0f, 0.0f };	// No velocity for now
		m_channel->set3DAttributes(&position, &velocity);
	}

	void FMODChannelInstance::ApplyMinMaxDistance()
	{
		if (m_channel && m_minMaxDistance)
		{
			m_channel->set3DMinMaxDistance(m_minMaxDistance->first, m_minMaxDistance->second);
		}
	}

	void FMODChannelInstance::ApplyPlaybackPosition()
	{
		FMOD::Sound* sound = nullptr;
		unsigned int lengthMs = 0;
		if (!m_channel || !m_playbackPosition || m_channel->getCurrentSound(&sound) != FMOD_OK || !sound
			|| sound->getLength(&lengthMs, FMOD_TIMEUNIT_MS) != FMOD_OK || lengthMs == 0)
		{
			return;
		}

		// A stream opened with FMOD_NONBLOCKING winds in the background and is silent until it is there.
		// For any other stream this call waits for the disk and the stream thread, which takes 30-70 ms.
		const auto positionMs = static_cast<unsigned int>(std::max(0.0f, *m_playbackPosition) * 1000.0f) % lengthMs;
		m_channel->setPosition(positionMs, FMOD_TIMEUNIT_MS);
	}

	void FMODChannelInstance::ApplyFade()
	{
		FMOD::System* system = nullptr;
		int sampleRate = 0;
		unsigned long long clock = 0;
		if (!m_channel || !m_fade || m_channel->getSystemObject(&system) != FMOD_OK
			|| system->getSoftwareFormat(&sampleRate, nullptr, nullptr) != FMOD_OK || m_channel->getDSPClock(nullptr, &clock) != FMOD_OK)
		{
			return;
		}

		const unsigned long long end = clock + static_cast<unsigned long long>(std::max(0.0f, m_fade->seconds) * static_cast<float>(sampleRate));
		m_channel->removeFadePoints(0, std::numeric_limits<unsigned long long>::max());
		m_channel->addFadePoint(clock, m_fade->from);
		m_channel->addFadePoint(end, m_fade->to);
		if (m_fade->stopWhenDone)
		{
			m_channel->setDelay(0, end, true);
		}
	}

	FMODAudio::FMODAudio(const bool useDevice)
		: m_system(nullptr), m_useDevice(useDevice), m_lastCleanupTime(0), m_currentTime(0)
	{
		ILOG("Using FMOD audio system");

		m_nextSoundInstanceIndex = 0;
		m_soundInstanceVector.resize(100);
	}

	FMODAudio::~FMODAudio()
	{
		// FMOD deadlocks when it is released while a stream opened with FMOD_NONBLOCKING still plays, loads or
		// rewinds. Stopping a stream rewinds it, so stop everything first and then wait for all of them.
		StopAllSounds();
		for (FMODSoundInstance& instance : m_soundInstanceVector)
		{
			WaitUntilOpened(instance.GetFMODSound());
		}

		for (auto*& group : m_categoryGroups)
		{
			if (group)
			{
				group->release();
				group = nullptr;
			}
		}

		// The master channel group is owned by the FMOD system and must not be released manually.
		m_masterGroup = nullptr;

		if (m_system)
		{
			m_system->release();
			m_system = nullptr;
		}
	}

	void FMODAudio::Create()
	{
		FMOD_RESULT result;

		result = FMOD::System_Create(&m_system);
		if (result != FMOD_OK)
		{
			ELOG("FMOD (" << result << "): " << FMOD_ErrorString(result));
			return;
		}

		if (!m_useDevice)
		{
			m_system->setOutput(FMOD_OUTPUTTYPE_NOSOUND);
		}

		// Scene cameras use a right-handed basis (forward = -Z, up = +Y).
		result = m_system->init(MaximumSoundChannels, FMOD_INIT_3D_RIGHTHANDED, 0);
		if (result != FMOD_OK)
		{
			m_system->release();
			m_system = nullptr;
			
			ELOG("FMOD (" << result << "): " << FMOD_ErrorString(result));
			return;
		}
		
		m_system->set3DSettings(DopperScale, DistanceFactor, RolloffScale);

		result = m_system->setFileSystem(&FMODFileOpenCallback, &FMODFileCloseCallback, &FMODFileReadCallback, &FMODFileSeekCallback, nullptr, nullptr, 2048);
		if (result != FMOD_OK)
		{
			m_system->release();
			m_system = 0;

			ELOG("FMOD (" << result << "): " << FMOD_ErrorString(result));
			return;
		}

		// Set up one channel group per sound category, all routed through the master group,
		// so category and master volume / mute can be adjusted independently at runtime.
		result = m_system->getMasterChannelGroup(&m_masterGroup);
		if (result != FMOD_OK)
		{
			m_masterGroup = nullptr;
			ELOG("FMOD (" << result << "): " << FMOD_ErrorString(result));
		}

		static const char* const s_categoryGroupNames[static_cast<size_t>(SoundCategory::Count_)] = {
			"SoundEffects", "Music", "Ambience", "Interface", "Voice"
		};

		for (size_t i = 0; i < static_cast<size_t>(SoundCategory::Count_); ++i)
		{
			result = m_system->createChannelGroup(s_categoryGroupNames[i], &m_categoryGroups[i]);
			if (result != FMOD_OK)
			{
				m_categoryGroups[i] = nullptr;
				ELOG("FMOD (" << result << "): " << FMOD_ErrorString(result));
				continue;
			}

			if (m_masterGroup)
			{
				m_masterGroup->addGroup(m_categoryGroups[i]);
			}

			m_categoryGroups[i]->setVolume(m_categoryVolumes[i]);
			m_categoryGroups[i]->setMute(m_categoryMuted[i]);
		}

		if (m_masterGroup)
		{
			m_masterGroup->setVolume(m_masterVolume);
			m_masterGroup->setMute(m_masterMuted);
		}
	}

	void FMODAudio::Destroy()
	{
		// Release the underwater low-pass explicitly rather than leaving it attached to the master
		// group for the system teardown to find.
		if (m_lowPassDsp)
		{
			if (m_masterGroup)
			{
				m_masterGroup->removeDSP(m_lowPassDsp);
			}

			m_lowPassDsp->release();
			m_lowPassDsp = nullptr;
			m_lowPassCutoffHz = 0.0f;
		}
	}

	void FMODAudio::SetListenerOrientation(const Vector3& forward, const Vector3& up)
	{
		m_listenerForward = forward.NormalizedCopy();
		m_listenerUp = up.NormalizedCopy();
	}

	void FMODAudio::Update(const Vector3& listenerPos, float time)
	{
		FMOD_VECTOR listenerPosition;
		FMOD_VECTOR listenerForward;
		FMOD_VECTOR listenerUp;
		FMOD_VECTOR listenerVelocity;
		Vector3 vectorVelocity;
		Vector3 vectorForward;
		Vector3 vectorUp;
		
		// Calculate velocity
		if (time > 0.0f)
		{
			vectorVelocity = (listenerPos - m_prevListenerPosition) / time;
		}
		else
		{
			vectorVelocity = Vector3::Zero;
		}
		
		listenerPosition.x = listenerPos.x;
		listenerPosition.y = listenerPos.y;
		listenerPosition.z = listenerPos.z;
		
		listenerForward.x = m_listenerForward.x;
		listenerForward.y = m_listenerForward.y;
		listenerForward.z = m_listenerForward.z;
		
		listenerUp.x = m_listenerUp.x;
		listenerUp.y = m_listenerUp.y;
		listenerUp.z = m_listenerUp.z;
		
		// Intentionally zero: the Doppler scale is 1.0, so a listener velocity would shift the pitch of every 3D sound while moving.
		listenerVelocity.x = 0.0f;
		listenerVelocity.y = 0.0f;
		listenerVelocity.z = 0.0f;

		m_system->set3DListenerAttributes(0, &listenerPosition, &listenerVelocity, &listenerForward, &listenerUp);

		// Increment current time
		m_currentTime++;

		// Periodically clean up unused sounds
		CleanupUnusedSounds();

		for (FMODChannelInstance& channel : m_channelArray)
		{
			if (channel.IsWaiting())
			{
				if (!IsChannelLoading(channel))
				{
					StartChannel(channel);
				}
			}
			else if (channel.GetFMODChannel() && !channel.IsInUse())
			{
				// The sound has ended
				channel.Clear();
			}
		}

		m_system->update();

		m_prevListenerPosition = listenerPos;
	}

	SoundIndex FMODAudio::CreateSound(const String& fileName)
	{
		return CreateSound(fileName, SoundType::Sound3D);
	}

	SoundIndex FMODAudio::CreateStream(const String& fileName)
	{
		return CreateSound(fileName, SoundType::Sound2D);
	}

	SoundIndex FMODAudio::CreateLoopedSound(const String& fileName)
	{
		return CreateSound(fileName, SoundType::SoundLooped3D);
	}

	SoundIndex FMODAudio::CreateLoopedStream(const String& fileName)
	{
		return CreateSound(fileName, SoundType::SoundLooped2D);
	}

	SoundIndex FMODAudio::CreateLoopedStream3D(const String& fileName)
	{
		return CreateSound(fileName, SoundType::StreamLooped3D);
	}

	SoundIndex FMODAudio::CreateSound(const String& fileName, SoundType type)
	{
		// Check cache first
		String cacheKey = fileName + "_" + std::to_string(static_cast<int>(type));
		auto it = m_soundCache.find(cacheKey);
		if (it != m_soundCache.end())
		{
			// Update last used time
			it->second.lastUsedTime = m_currentTime;
			return it->second.soundIndex;
		}

		FMOD_RESULT result;
		FMOD::Sound *sound;
		String fullPathName;
		FMODSoundInstance *newSoundInstance;

		// Check if that sound already exists
		SoundIndex soundIndex = FindSound(fileName, type);
		if (soundIndex != InvalidSound)
		{
			return soundIndex;
		}

		// Apply file name
		fullPathName = fileName;

		if (!AssetRegistry::HasFile(fileName))
		{
			ELOG("Could not find sound " << fileName << "!");
			return InvalidSound;
		}
		
		// Create new sound instance
		IncrementNextSoundInstanceIndex();
		newSoundInstance = &m_soundInstanceVector[m_nextSoundInstanceIndex];
		newSoundInstance->SetFileName(fullPathName);
		newSoundInstance->SetType(type);

		const String instanceName = EncodeInstanceName(newSoundInstance);

		switch (type)
		{
		case SoundType::Sound3D:
			result = m_system->createSound(instanceName.c_str(), FMOD_3D, 0, &sound);
			break;

		// Loops are large and nobody waits for their first beat, so FMOD opens them on its loader thread; the
		// file callbacks it runs there only use the thread-safe AssetRegistry. A channel that plays such a
		// sound before it is ready waits for it (FMODChannelInstance).
		//
		// For streams FMOD_NONBLOCKING also keeps winding off the calling thread: opening one, moving to a start
		// position and rewinding a stopped one took 30-100 ms per frame for zone music, ambience and water.
		case SoundType::SoundLooped3D:
			result = m_system->createSound(instanceName.c_str(), FMOD_LOOP_NORMAL | FMOD_3D | FMOD_NONBLOCKING, 0, &sound);
			break;

		case SoundType::StreamLooped3D:
			result = m_system->createStream(instanceName.c_str(), FMOD_LOOP_NORMAL | FMOD_3D | FMOD_NONBLOCKING, 0, &sound);
			break;

		case SoundType::Sound2D:
			result = m_system->createSound(instanceName.c_str(), FMOD_DEFAULT, 0, &sound);
			break;

		case SoundType::SoundLooped2D:
			result = m_system->createStream(instanceName.c_str(), FMOD_LOOP_NORMAL | FMOD_2D | FMOD_NONBLOCKING, 0, &sound);
			break;

		default:
			ELOG("Could not load sound " << fileName << ": Invalid sound type!");
			return InvalidSound;
		}
		
		if (result != FMOD_OK)
		{
			ELOG("Could not load sound " << fileName << " (" << result << "): " << FMOD_ErrorString(result));
			return InvalidSound;
		}
		
		newSoundInstance->SetFMODSound(sound);

		// Add to cache
		SoundCacheEntry cacheEntry;
		cacheEntry.soundIndex = m_nextSoundInstanceIndex;
		cacheEntry.lastUsedTime = m_currentTime;
		m_soundCache[cacheKey] = cacheEntry;

		return m_nextSoundInstanceIndex;
	}

	void FMODAudio::PlaySound(SoundIndex sound, ChannelIndex* channelIndex, float priority, SoundCategory category)
	{
		PlaySoundInternal(sound, channelIndex, priority, category, nullptr, 0.0f, 0.0f);
	}

	void FMODAudio::PlaySound3D(SoundIndex sound, ChannelIndex* channelIndex, const Vector3& position, float minDistance, float maxDistance, float priority, SoundCategory category)
	{
		PlaySoundInternal(sound, channelIndex, priority, category, &position, minDistance, maxDistance);
	}

	void FMODAudio::PlaySoundInternal(SoundIndex sound, ChannelIndex* channelIndex, float priority, SoundCategory category, const Vector3* position, float minDistance, float maxDistance)
	{
		if (sound == InvalidSound)
		{
			return;
		}

		// Increment time for channel tracking
		m_currentTime++;

		// Update last used time for this sound in cache
		for (auto& pair : m_soundCache)
		{
			if (pair.second.soundIndex == sound)
			{
				pair.second.lastUsedTime = m_currentTime;
				break;
			}
		}

		ASSERT((sound >= 0) && (static_cast<size_t>(sound) < m_soundInstanceVector.size()));
		const FMODSoundInstance& instance = m_soundInstanceVector[sound];

		// Distance cull: don't even start non-looped 3D one-shots that the listener could
		// never hear - they would only waste a channel while being silent.
		if (position && instance.GetType() == SoundType::Sound3D)
		{
			if (m_prevListenerPosition.GetSquaredDistanceTo(*position) > maxDistance * maxDistance)
			{
				if (channelIndex) *channelIndex = InvalidChannel;
				return;
			}
		}

		// Find a suitable channel
		ChannelIndex channelIndexTemp;
		if (channelIndex && *channelIndex != InvalidChannel)
		{
			// Use the specified channel if provided, but first stop any sound playing on it
			channelIndexTemp = *channelIndex;
			m_channelArray[channelIndexTemp].Stop();
		}
		else
		{
			// Find an available channel based on priority
			channelIndexTemp = FindAvailableChannel(priority);
			if (channelIndexTemp == InvalidChannel)
			{
				WLOG("Could not find available channel for sound with priority " << priority);
				if (channelIndex) *channelIndex = InvalidChannel;
				return;
			}
		}

		FMODChannelInstance& channel = m_channelArray[channelIndexTemp];
		channel.Reserve(sound, category, priority, m_currentTime);
		if (position)
		{
			channel.SetWorldPosition(*position);
			channel.SetMinMaxDistance(minDistance, maxDistance);
		}

		// A sound that still loads keeps the channel and starts in Update
		if (!IsChannelLoading(channel) && !StartChannel(channel))
		{
			channelIndexTemp = InvalidChannel;
		}

		if (channelIndex)
		{
			*channelIndex = channelIndexTemp;
		}
	}

	bool FMODAudio::IsChannelLoading(const FMODChannelInstance& channel)
	{
		return IsSoundLoading(channel.GetSoundIndex());
	}

	bool FMODAudio::StartChannel(FMODChannelInstance& channel)
	{
		FMODSoundInstance& instance = m_soundInstanceVector[channel.GetSoundIndex()];
		FMOD::Sound* sound = instance.GetFMODSound();

		FMOD_RESULT result = channel.Start(*m_system, sound, Is3D(instance.GetType()), m_categoryGroups[static_cast<size_t>(channel.GetCategory())]);
		if (result == FMOD_OK)
		{
			return true;
		}

		// A file that could not be opened in the background reports its error here
		FMOD_OPENSTATE state = FMOD_OPENSTATE_READY;
		if (const FMOD_RESULT openResult = sound ? sound->getOpenState(&state, nullptr, nullptr, nullptr) : FMOD_OK; openResult != FMOD_OK)
		{
			result = openResult;
		}

		ELOG("Could not play sound " << instance.GetFileName() << " (" << result << "): " << FMOD_ErrorString(result));
		channel.Clear();
		return false;
	}

	void FMODAudio::StopSound(ChannelIndex* channelIndex)
	{
		assert(channelIndex);

		if (*channelIndex == InvalidChannel)
		{
			return;
		}

		// Validate channel index is within bounds
		assert(*channelIndex < MaximumSoundChannels);

		m_channelArray[*channelIndex].Stop();
		*channelIndex = InvalidChannel;
	}

	void FMODAudio::FadeChannel(const ChannelIndex channelIndex, const float from, const float to, const float seconds, const bool stopWhenDone)
	{
		if (channelIndex == InvalidChannel)
		{
			return;
		}

		assert(channelIndex < MaximumSoundChannels);
		m_channelArray[channelIndex].Fade(from, to, seconds, stopWhenDone);

		// The caller may block for a while before the next regular update
		m_system->update();
	}

	void FMODAudio::StopAllSounds()
	{
		for (FMODChannelInstance& channel : m_channelArray)
		{
			channel.Stop();
		}
	}

	SoundIndex FMODAudio::FindSound(const String& fileName, SoundType type)
	{
		SoundIndex vectorIndex;
		SoundIndex vectorCapacity;

		vectorCapacity = m_soundInstanceVector.size();
		for (vectorIndex = 0; vectorIndex < vectorCapacity; vectorIndex++)
		{
			const FMODSoundInstance &instance = m_soundInstanceVector[vectorIndex];
			if ((type == instance.GetType()) && (fileName == instance.GetFileName()))
			{
				return vectorIndex;
			}
		}

		return InvalidSound;
	}

	void FMODAudio::Set3DMinMaxDistance(const ChannelIndex channelIndex, const float minDistance, const float maxDistance)
	{
		if (channelIndex != InvalidChannel)
		{
			m_channelArray[channelIndex].SetMinMaxDistance(minDistance, maxDistance);
		}
	}

	void FMODAudio::Set3DPosition(const ChannelIndex channelIndex, const Vector3& position)
	{
		if (channelIndex != InvalidChannel)
		{
			m_channelArray[channelIndex].SetWorldPosition(position);
		}
	}

	void FMODAudio::Set3DListenerRelativePosition(const ChannelIndex channelIndex, const Vector3& offset)
	{
		if (channelIndex == InvalidChannel)
		{
			return;
		}

		// Right-handed listener space faces -Z. Head-relative playback prevents the
		// player from overtaking a footstep and hearing its tail switch to the other ear.
		const Vector3 right = m_listenerForward.Cross(m_listenerUp).NormalizedCopy();
		m_channelArray[channelIndex].SetListenerRelativePosition(Vector3(offset.Dot(right), offset.Dot(m_listenerUp), -offset.Dot(m_listenerForward)));
	}

	float FMODAudio::GetSoundLength(SoundIndex sound)
	{
		if (sound == InvalidSound)
		{
			return 0.0f;
		}

		ASSERT((sound >= 0) && (static_cast<size_t>(sound) < m_soundInstanceVector.size()));

		unsigned int   soundLength;   // length in milliseconds
		FMOD_RESULT    result;

		FMODSoundInstance &soundInstance = m_soundInstanceVector[sound];
		if (soundInstance.GetFMODSound())
		{
			WaitUntilOpened(soundInstance.GetFMODSound());
			result = soundInstance.GetFMODSound()->getLength(&soundLength, FMOD_TIMEUNIT_MS);
			if (result != FMOD_OK)
			{
				ELOG("Could not get sound length (" << result << "): " << FMOD_ErrorString(result));
				return 0.0f;
			}

			return (float)soundLength / 1000.0f;
		}

		return 0.0f;
	}

	bool FMODAudio::IsSoundLoading(const SoundIndex sound)
	{
		if (sound == InvalidSound || static_cast<size_t>(sound) >= m_soundInstanceVector.size())
		{
			return false;
		}

		return IsOpening(m_soundInstanceVector[sound].GetFMODSound());
	}

	ISoundInstance* FMODAudio::GetSoundInstance(SoundIndex sound)
	{
		if (sound == InvalidSound)
		{
			return 0;
		}

		return &m_soundInstanceVector[sound];
	}

	IChannelInstance* FMODAudio::GetChannelInstance(ChannelIndex channel)
	{
		if (channel == InvalidChannel)
		{
			return 0;
		}

		assert((channel >= 0) && (channel < MaximumSoundChannels));

		return &m_channelArray[channel];
	}

	void FMODAudio::SetMasterVolume(float volume)
	{
		m_masterVolume = volume;

		if (m_masterGroup)
		{
			m_masterGroup->setVolume(volume);
		}
	}

	void FMODAudio::SetMasterMuted(bool muted)
	{
		m_masterMuted = muted;

		if (m_masterGroup)
		{
			m_masterGroup->setMute(muted);
		}
	}

	void FMODAudio::SetCategoryVolume(SoundCategory category, float volume)
	{
		ASSERT(category < SoundCategory::Count_);

		m_categoryVolumes[static_cast<size_t>(category)] = volume;

		if (FMOD::ChannelGroup* group = m_categoryGroups[static_cast<size_t>(category)])
		{
			group->setVolume(volume);
		}
	}

	void FMODAudio::SetCategoryMuted(SoundCategory category, bool muted)
	{
		ASSERT(category < SoundCategory::Count_);

		m_categoryMuted[static_cast<size_t>(category)] = muted;

		if (FMOD::ChannelGroup* group = m_categoryGroups[static_cast<size_t>(category)])
		{
			group->setMute(muted);
		}
	}

	void FMODAudio::SetLowPassCutoff(float cutoffHz)
	{
		if (m_lowPassCutoffHz == cutoffHz)
		{
			return;
		}

		m_lowPassCutoffHz = cutoffHz;

		if (!m_system || !m_masterGroup)
		{
			return;
		}

		// A cutoff of zero means "dry". Tear the DSP out rather than parking it at an inaudibly
		// high cutoff, so time spent out of water costs no DSP processing at all.
		if (cutoffHz <= 0.0f)
		{
			if (m_lowPassDsp)
			{
				m_masterGroup->removeDSP(m_lowPassDsp);
				m_lowPassDsp->release();
				m_lowPassDsp = nullptr;
			}

			return;
		}

		if (!m_lowPassDsp)
		{
			if (m_system->createDSPByType(FMOD_DSP_TYPE_LOWPASS, &m_lowPassDsp) != FMOD_OK || !m_lowPassDsp)
			{
				WLOG("Failed to create the underwater low-pass DSP; audio will not be muffled");
				m_lowPassDsp = nullptr;
				return;
			}

			m_masterGroup->addDSP(FMOD_CHANNELCONTROL_DSP_TAIL, m_lowPassDsp);
		}

		// FMOD's low-pass accepts 10Hz .. 22kHz; anything outside that range is rejected and the
		// filter silently keeps its previous cutoff.
		const float clamped = cutoffHz < 10.0f ? 10.0f : (cutoffHz > 22000.0f ? 22000.0f : cutoffHz);
		m_lowPassDsp->setParameterFloat(FMOD_DSP_LOWPASS_CUTOFF, clamped);
	}

	void FMODAudio::IncrementNextSoundInstanceIndex()
	{
		m_nextSoundInstanceIndex++;

		// Grow the deque if the new index doesn't exist yet.
		// std::deque guarantees that push_back never invalidates pointers or
		// references to existing elements, so FMOD streaming callbacks that hold
		// a FMODSoundInstance* are safe across this growth.
		while (m_nextSoundInstanceIndex >= m_soundInstanceVector.size())
		{
			m_soundInstanceVector.emplace_back();
		}
	}

	FMOD_RESULT F_CALL FMODAudio::FMODFileOpenCallback(const char *name, unsigned int *filesize, void **handle, void *userdata)
	{
		assert(name);

		// Create sound instance pointer
		FMODSoundInstance *soundInstance = reinterpret_cast<FMODSoundInstance *>(static_cast<uintptr_t>(std::strtoull(name, nullptr, 16)));
		if (!soundInstance)
		{
			*filesize = 0;
			return FMOD_ERR_FILE_NOTFOUND;
		}

		*handle = (void *)soundInstance;

		soundInstance->SetStream(AssetRegistry::OpenFile(soundInstance->GetFileName()));
		if (!soundInstance->GetStream())
		{
			*filesize = 0;
			return FMOD_ERR_FILE_NOTFOUND;
		}

		soundInstance->GetStream()->seekg(0, std::ios::end);
		auto size = soundInstance->GetStream()->tellg();
		soundInstance->GetStream()->seekg(0, std::ios::beg);

		*filesize = static_cast<unsigned int>(size);
		return FMOD_OK;
	}

	FMOD_RESULT F_CALL FMODAudio::FMODFileCloseCallback(void* handle, void* userdata)
	{
		FMODSoundInstance *soundInstance;
		soundInstance = static_cast<FMODSoundInstance *>(handle);
		soundInstance->SetStream(nullptr);

		return FMOD_OK;
	}

	FMOD_RESULT F_CALL FMODAudio::FMODFileReadCallback(void* handle, void* buffer, unsigned int sizebytes, unsigned int* bytesread, void* userdata)
	{
		FMODSoundInstance *soundInstance;
		soundInstance = static_cast<FMODSoundInstance *>(handle);

		if (!soundInstance->GetStream())
		{
			*bytesread = 0;
			return FMOD_ERR_FILE_EOF;
		}

		soundInstance->GetStream()->read((char*)buffer, sizebytes);
		*bytesread = static_cast<unsigned int>(soundInstance->GetStream()->gcount());
		if (*bytesread < sizebytes)
		{
			soundInstance->GetStream()->clear();
			return FMOD_ERR_FILE_EOF;
		}

		return FMOD_OK;
	}

	FMOD_RESULT F_CALL FMODAudio::FMODFileSeekCallback(void* handle, unsigned int pos, void* userdata)
	{
		FMODSoundInstance *soundInstance;

		soundInstance = static_cast<FMODSoundInstance *>(handle);

		if (!soundInstance->GetStream())
		{
			return FMOD_ERR_FILE_EOF;
		}

		soundInstance->GetStream()->seekg(pos, std::ios::beg);

		return FMOD_OK;
	}

	ChannelIndex FMODAudio::FindAvailableChannel(float priority)
	{
		// First try to find an inactive channel. Going around keeps the index of a sound that has just ended out of
		// use for as long as possible: its caller may still hold it and would then stop or move the next sound.
		for (int offset = 1; offset <= MaximumSoundChannels; offset++)
		{
			const ChannelIndex i = (m_lastFreeChannel + offset) % MaximumSoundChannels;
			if (!m_channelArray[i].IsInUse())
			{
				m_lastFreeChannel = i;
				return i;
			}
		}

		// If all channels are active, find the oldest, lowest priority channel
		ChannelIndex oldestChannel = 0;
		float lowestPriority = std::numeric_limits<float>::max();
		uint64_t oldestTime = m_currentTime;

		for (ChannelIndex i = 0; i < MaximumSoundChannels; i++)
		{
			// Skip channels with higher priority than the requested sound
			if (m_channelArray[i].GetPriority() > priority)
				continue;

			// Find the oldest channel with the lowest priority
			if (m_channelArray[i].GetPriority() < lowestPriority ||
				(m_channelArray[i].GetPriority() == lowestPriority &&
					m_channelArray[i].GetLastPlayTime() < oldestTime))
			{
				lowestPriority = m_channelArray[i].GetPriority();
				oldestTime = m_channelArray[i].GetLastPlayTime();
				oldestChannel = i;
			}
		}

		// If we found a channel with lower priority, stop it and reuse
		if (lowestPriority < priority || oldestTime < m_currentTime)
		{
			m_channelArray[oldestChannel].Stop();
			return oldestChannel;
		}

		// No suitable channel found
		return InvalidChannel;
	}

	SoundIndex FMODAudio::AllocateSoundIndex()
	{
		if (!m_freeSoundIndices.empty())
		{
			SoundIndex index = m_freeSoundIndices.back();
			m_freeSoundIndices.pop_back();
			return index;
		}

		IncrementNextSoundInstanceIndex();
		return m_nextSoundInstanceIndex;
	}

	void FMODAudio::ReleaseSoundIndex(SoundIndex index)
	{
		if (index != InvalidSound && index < m_soundInstanceVector.size())
		{
			// Release the FMOD sound object before clearing
			FMODSoundInstance& instance = m_soundInstanceVector[index];
			FMOD::Sound* sound = instance.GetFMODSound();
			if (sound)
			{
				sound->release();
			}
			
			m_soundInstanceVector[index].Clear();
			m_freeSoundIndices.push_back(index);
		}
	}

	void FMODAudio::CleanupUnusedSounds(bool forceCleanup)
	{
		if (!forceCleanup && (m_currentTime - m_lastCleanupTime < CleanupInterval))
		{
			return;
		}

		m_lastCleanupTime = m_currentTime;

		// Check which sounds are currently being used by active channels
		std::unordered_set<SoundIndex> activeSounds;

		for (int i = 0; i < MaximumSoundChannels; i++)
		{
			if (m_channelArray[i].IsInUse())
			{
				SoundIndex soundIndex = m_channelArray[i].GetSoundIndex();
				if (soundIndex != InvalidSound)
				{
					activeSounds.insert(soundIndex);
				}
			}
		}

		// For cached sounds that haven't been used recently, release them
		std::vector<String> soundsToRemove;
		const uint64_t unusedTimeThreshold = 5000; // Remove sounds not used for 5000 updates

		for (const auto& pair : m_soundCache)
		{
			const SoundCacheEntry& entry = pair.second;
			
			// Skip if sound is currently active
			if (activeSounds.find(entry.soundIndex) != activeSounds.end())
			{
				continue;
			}

			// A stream that was just stopped still rewinds. Releasing it now would wait for that, and FMOD can
			// even deadlock on it. The next cleanup gets it.
			if (IsSoundLoading(entry.soundIndex))
			{
				continue;
			}

			// Check if sound hasn't been used recently
			if (m_currentTime - entry.lastUsedTime > unusedTimeThreshold)
			{
				soundsToRemove.push_back(pair.first);
			}
		}

		// Remove unused sounds from cache and release their indices
		for (const auto& soundName : soundsToRemove)
		{
			auto it = m_soundCache.find(soundName);
			if (it != m_soundCache.end())
			{
				ReleaseSoundIndex(it->second.soundIndex);
				m_soundCache.erase(it);
			}
		}
	}
}

#endif

