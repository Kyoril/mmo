
#pragma once

#include "base/typedefs.h"
#include "math/vector3.h"

namespace mmo
{
	enum class SoundType
	{
		Invalid,

		Sound3D,

		SoundLooped3D,

		Sound2D,

		SoundLooped2D,

		/// Streamed, looped, positional sound. A stream can only play on one channel at a time.
		StreamLooped3D,
	};

	/// Enumerates sound categories which can be individually adjusted in volume or muted
	/// entirely by the player. Keep the numeric values aligned with the SoundEntryCategory
	/// enum in proto_data/sounds.proto.
	enum class SoundCategory : uint8
	{
		/// Combat, footsteps, spells and other world sound effects. This is the default category.
		SoundEffects = 0,

		/// Background music.
		Music,

		/// Looping zone ambience.
		Ambience,

		/// UI interaction sounds.
		Interface,

		/// Voice lines (npc greetings, player cast error lines, quest narration).
		Voice,

		Count_
	};

	typedef int32 SoundIndex;
	typedef int32 ChannelIndex;

	static constexpr SoundIndex InvalidSound = -1;
	static constexpr ChannelIndex InvalidChannel = -1;

	/// Upper limit of a random start offset for loops, in seconds (see IChannelInstance::SetPlaybackPosition). A
	/// multiple of the usual loop lengths, so every point of the loop is about equally likely.
	static constexpr float MaxLoopStartOffset = 600.0f;

	class ISoundInstance
	{
	public:
		virtual ~ISoundInstance() = default;

	public:
		virtual void Clear() = 0;
		virtual SoundType GetType() const = 0;
		virtual void SetType(SoundType type) = 0;
	};

	class IChannelInstance
	{
	public:
		virtual ~IChannelInstance() = default;

	public:
		virtual void Clear() = 0;

		virtual void SetPitch(float value) = 0;
		virtual float GetPitch() const = 0;

		virtual void SetVolume(float volume) = 0;
		virtual float GetVolume() const = 0;

		/// @brief Moves playback to the given time. Looped sounds wrap it into their length, so
		///        identical loops started together can be desynchronized with a random offset. That
		///        needs no length, which a sound only knows once its file is loaded: any number up to
		///        MaxLoopStartOffset will do.
		virtual void SetPlaybackPosition(float seconds) = 0;

		/// @brief Sets how widely a 3D sound spreads across the speakers.
		/// @param degrees Spread angle in degrees [0, 360]. 0 is a point source, larger values
		///        make a sound that surrounds the listener (e.g. a long river).
		virtual void Set3DSpread(float degrees) = 0;
	};

	class IAudio
	{
	public:
		virtual ~IAudio() = default;

	public:
		virtual void Create() = 0;
		virtual void Destroy() = 0;
		virtual void Update(const Vector3& listenerPosition, float time) = 0;
		/// Sets the listener's world-space facing and up vectors, matching the viewing camera.
		/// Audio backends without spatial output may leave this as a no-op.
		virtual void SetListenerOrientation(const Vector3&, const Vector3&) {}
		virtual SoundIndex CreateSound(const String& fileName) = 0;
		virtual SoundIndex CreateStream(const String& fileName) = 0;
		virtual SoundIndex CreateLoopedSound(const String& fileName) = 0;
		virtual SoundIndex CreateLoopedStream(const String &fileName) = 0;
		/// Creates a streamed, looped sound which can be positioned in 3D space.
		virtual SoundIndex CreateLoopedStream3D(const String& fileName) = 0;
		virtual SoundIndex CreateSound(const String& fileName, SoundType type) = 0;
		/// Plays a sound. If its file is still loading, the sound keeps the returned channel and starts there
		/// in a later Update, with everything that was set on the channel until then; stopping the channel
		/// earlier keeps it from starting. Neither this call nor the setters ever wait for a file.
		virtual void PlaySound(SoundIndex sound, ChannelIndex *channelIndex, float priority = 1.0f, SoundCategory category = SoundCategory::SoundEffects) = 0;
		/// Plays a 3D sound at the given world position, applying position and min/max distance
		/// before the sound becomes audible. Non-looped 3D sounds whose position is further away
		/// from the listener than maxDistance are not started at all and *channelIndex is set to
		/// InvalidChannel.
		virtual void PlaySound3D(SoundIndex sound, ChannelIndex *channelIndex, const Vector3& position, float minDistance, float maxDistance, float priority = 1.0f, SoundCategory category = SoundCategory::SoundEffects) = 0;
		virtual void StopSound(ChannelIndex *channelIndex) = 0;
		/// @brief Fades a playing channel, on top of its own volume.
		/// @details The mixer runs the fade by itself, so it stays smooth while the calling thread is busy, for
		///	         example while a world is loading. A new fade replaces one that is still running.
		/// @param from, to Volume factors [0, 1] at the start and the end of the fade.
		/// @param stopWhenDone Whether the channel stops at the end of the fade.
		virtual void FadeChannel(ChannelIndex /*channelIndex*/, float /*from*/, float /*to*/, float /*seconds*/, bool /*stopWhenDone*/) {}
		virtual void StopAllSounds() = 0;
		virtual SoundIndex FindSound(const String& fileName, SoundType type) = 0;
		virtual void Set3DMinMaxDistance(ChannelIndex channelIndex, float minDistance, float maxDistance) = 0;
		virtual void Set3DPosition(ChannelIndex channelIndex, const Vector3& position) = 0;
		/// Places a sound at an offset from the listener and keeps it attached as the listener moves.
		/// The offset is supplied in world directions and converted to listener space at this call.
		virtual void Set3DListenerRelativePosition(ChannelIndex, const Vector3&) {}
		/// Gets the length of a sound in seconds. Waits for the file if it is still loading, so do not ask for
		/// the length of a loop that was just created.
		virtual float GetSoundLength(SoundIndex sound) = 0;
		/// Whether a sound is still being opened in the background, which all looped sounds are.
		virtual bool IsSoundLoading(SoundIndex /*sound*/) { return false; }
		virtual ISoundInstance* GetSoundInstance(SoundIndex sound) = 0;
		virtual IChannelInstance* GetChannelInstance(ChannelIndex channel) = 0;

		/// Sets the master volume applied on top of all category volumes. Range [0, 1].
		virtual void SetMasterVolume(float volume) = 0;
		/// Mutes or unmutes all sound output without touching any volume values.
		virtual void SetMasterMuted(bool muted) = 0;
		/// Sets the volume of a single sound category. Range [0, 1].
		virtual void SetCategoryVolume(SoundCategory category, float volume) = 0;
		/// Mutes or unmutes a single sound category without touching any volume values.
		virtual void SetCategoryMuted(SoundCategory category, bool muted) = 0;

		/// Applies a low-pass filter across all sound output, used to muffle the world while the
		/// player is submerged.
		/// @param cutoffHz Cutoff frequency in Hz. Values at or below zero remove the filter
		///        entirely rather than setting an inaudible cutoff, so the dry path costs nothing.
		/// @remark Callers are expected to ramp this over a transition rather than switching it in
		///         one step: an instant cutoff change is audible as a click.
		virtual void SetLowPassCutoff(float cutoffHz) = 0;

	};
}
