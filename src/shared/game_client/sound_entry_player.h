// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "math/vector3.h"

#include "shared/audio/audio.h"
#include "client_data/project.h"

#include <unordered_map>
#include <vector>

namespace mmo
{
	/// @brief Plays SoundEntry data records (ClientDB sounds) through the audio system.
	///
	/// A sound entry describes one or more sound files together with playback settings
	/// (category, 2D/3D, looping, streaming, volume, pitch variation, attenuation).
	/// Systems that reference sounds by id (zone music, race voice lines, server-triggered
	/// sounds) use this class instead of talking to IAudio directly.
	class SoundEntryPlayer final : public NonCopyable
	{
	public:
		explicit SoundEntryPlayer(IAudio& audio, const proto_client::SoundManager& sounds);

	public:
		/// @brief Plays a sound entry as a global (2D) sound. 3D entries are played
		/// unpositioned as well, so prefer the positional overload for those.
		/// @param soundId Sound entry to play.
		/// @param priority Channel priority (see IAudio::PlaySound). Sounds of lower priority
		///	never steal the channel when all channels are busy.
		/// @return The channel the sound plays on, or InvalidChannel.
		ChannelIndex PlayEntry(uint32 soundId, float priority = 1.0f);

		/// @brief Creates the sound of an entry without playing it, picking the file the following
		/// PlayLoadedEntry plays. Streams keep opening in the background (see IAudio::IsSoundLoading).
		/// @return The sound to pass to PlayLoadedEntry, or InvalidSound.
		SoundIndex LoadEntry(uint32 soundId);

		/// @brief Plays a sound returned by LoadEntry as a global (2D) sound with the entry's settings.
		/// @param priority Channel priority; higher-priority channels are not stolen by lower ones.
		/// @return The channel the sound plays on, or InvalidChannel.
		ChannelIndex PlayLoadedEntry(uint32 soundId, SoundIndex sound, float priority = 1.0f);

		/// @brief Plays a sound entry at a world position. Non-looped 3D sounds out of
		/// hearing range are not started at all.
		/// @param priority Channel priority (see IAudio::PlaySound3D). Long-lived loops should use
		///	a priority above 1.0, or one-shots steal their channel once all channels are busy and
		///	the caller keeps moving or stopping a channel that now plays another sound.
		/// @return The channel the sound plays on, or InvalidChannel.
		ChannelIndex PlayEntry(uint32 soundId, const Vector3& position, float priority = 1.0f);

		/// @brief Plays a sound entry as a streamed, positioned loop (e.g. a river or waterfall).
		/// The file is picked like for PlayEntry (shuffle bag) but loaded through
		/// IAudio::CreateLoopedStream3D, regardless of the entry's 2D/3D flag, and played in
		/// the entry's category with the entry's volume and pitch.
		/// @remark A stream plays on one channel only, so at most one voice per entry may be
		///         live at any time. Callers must stop the previous channel first.
		/// @param priority Channel priority (see IAudio::PlaySound3D). Long-lived loops should use
		///	a priority above 1.0, or one-shots steal their channel once all channels are busy.
		/// @return The channel the sound plays on, or InvalidChannel.
		ChannelIndex PlayEntryPositionedLoop(uint32 soundId, const Vector3& position, float minDistance, float maxDistance, float priority = 1.0f);

		/// @brief Moves a playing positional voice, e.g. a loop that follows a unit.
		/// @param channel Channel returned by one of the play methods; InvalidChannel is ignored.
		void MoveChannel(ChannelIndex channel, const Vector3& position);

		/// @brief Stops a voice started by one of the play methods and resets the index to
		///	InvalidChannel. Stopping an InvalidChannel does nothing.
		void StopChannel(ChannelIndex& channel);

		/// @brief Gets the length of the (first) sound file of an entry in seconds.
		float GetEntryLength(uint32 soundId) const;

		/// Whether the entry plays as a positional (3D) sound. False for unknown ids.
		bool IsEntry3D(uint32 soundId) const;

		/// Whether the entry plays as a loop. False for unknown ids.
		bool IsEntryLooped(uint32 soundId) const;

		/// @brief Gets the distance in metres beyond which a 3D entry is inaudible (0 if unknown).
		float GetEntryMaxDistance(uint32 soundId) const;

		/// @brief Gets the configured base volume [0, 1] of an entry (1.0 if unknown).
		float GetEntryVolume(uint32 soundId) const;

		/// @brief Gets the configured fade-in duration of an entry in seconds (0 if unknown).
		float GetEntryFadeInSeconds(uint32 soundId) const;

		/// @brief Gets the configured fade-out duration of an entry in seconds (0 if unknown).
		float GetEntryFadeOutSeconds(uint32 soundId) const;

		/// @brief Lets music fade out over a scene change. The mixer runs the fade, so the music carries on
		///	while the next scene blocks the main thread, however long that takes.
		/// @param channel Channel of the music. The caller gives it up.
		/// @param seconds Length of the fade, unless FinishMusicFade ends it sooner.
		/// @param now Current time in milliseconds.
		void FadeOutMusic(ChannelIndex channel, float seconds, GameTime now);

		/// @brief Brings a fade started by FadeOutMusic to its end, once something else can be heard.
		///	Does nothing if there is none or it was brought to its end before.
		/// @param seconds The music is silent after at most this time.
		/// @param now Current time in milliseconds.
		void FinishMusicFade(float seconds, GameTime now);

	private:
		/// @brief Resolves the playback SoundType from the entry flags.
		static SoundType GetSoundTypeFromEntry(const proto_client::SoundEntry& entry);

		/// @brief Resolves the audio category from the entry category value.
		static SoundCategory GetCategoryFromEntry(const proto_client::SoundEntry& entry);

		/// @brief Loads a randomly picked file of the entry, or InvalidSound. Multi-file
		/// entries are picked shuffle-bag style (see NextShuffledFileIndex).
		SoundIndex LoadRandomFile(const proto_client::SoundEntry& entry);

		/// @brief Picks the next file index of a multi-file entry. Every file plays exactly
		/// once (in random order) before the bag reshuffles, and a new round never starts
		/// with the file that just played, so playback never repeats a file back-to-back.
		int NextShuffledFileIndex(const proto_client::SoundEntry& entry);

		/// @brief Applies volume and random pitch settings to a playing channel.
		void ApplyChannelSettings(ChannelIndex channel, const proto_client::SoundEntry& entry) const;

	private:
		/// @brief Shuffle-bag state of one multi-file sound entry.
		struct ShuffleState
		{
			/// Randomized file indices of the current round.
			std::vector<int> order;
			/// Next position in order to play.
			size_t next = 0;
			/// File index played most recently (-1 = none yet).
			int lastPlayed = -1;
		};

	private:
		IAudio& m_audio;
		const proto_client::SoundManager& m_sounds;
		std::unordered_map<uint32, ShuffleState> m_shuffleStates;

		/// Music which is fading out (see FadeOutMusic), or InvalidChannel.
		ChannelIndex m_fadingMusic = InvalidChannel;
		GameTime m_musicFadeStart = 0;
		float m_musicFadeSeconds = 0.0f;
	};

	/// @brief Manages a long-running looped sound slot (zone music, zone ambience) which
	/// smoothly crossfades whenever a different sound entry is requested.
	///
	/// When the requested entry changes, the currently playing sound fades out (over its
	/// own fade_out_ms) while the new one simultaneously fades in (over its fade_in_ms), so
	/// the two overlap for a true crossfade rather than a hard cut. Multiple outgoing sounds
	/// can be fading out at once (e.g. rapid zone changes).
	///
	/// A new sound starts only once its stream has opened in the background, so SetSound never
	/// blocks the frame; until then the previous sound keeps playing untouched.
	///
	/// Call SetSound whenever the desired entry changes (comparison is by entry id, never by
	/// channel, as audio channels are recycled), and Update once per frame to advance the fades.
	class CrossfadingSoundLoop final : public NonCopyable
	{
	public:
		explicit CrossfadingSoundLoop(SoundEntryPlayer& player, IAudio& audio);
		~CrossfadingSoundLoop();

	public:
		/// @brief Requests the given sound entry to play in this slot (0 = fade out to silence).
		/// If the entry is still fading out from an earlier transition, that copy is faded
		/// back in without restarting playback, so rapid back-and-forth changes stay smooth.
		void SetSound(uint32 soundId);

		/// @brief Like SetSound, but the audio mixer fades the new sound in instead of Update, so that it comes
		///        up evenly while the thread is busy loading a world.
		/// @remark Update must still be called now and then until the sound's stream has opened.
		/// @param fadeSeconds Duration of the fade-in, instead of the entry's own.
		void SetSoundWhileLoading(uint32 soundId, float fadeSeconds);

		/// @brief Advances the running fades, if any.
		void Update(float deltaSeconds);

		/// @brief Whether the requested sound has started, as opposed to one whose stream is still opening.
		[[nodiscard]] bool IsPlaying() const
		{
			return m_activeChannel != InvalidChannel;
		}

		/// @brief Immediately stops all playback (active and outgoing) without fading.
		void Stop();

		/// @brief Gets the id of the sound entry last requested: the one fading in / playing, or the
		/// one waiting for its stream to open (0 = none).
		[[nodiscard]] uint32 GetCurrentSoundId() const { return m_pendingSoundId != 0 ? m_pendingSoundId : m_activeSoundId; }

	private:
		/// @brief A sound that is currently fading out towards silence.
		struct FadingChannel
		{
			ChannelIndex channel = InvalidChannel;
			uint32 soundId = 0;
			float baseVolume = 1.0f;
			/// Normalized fade in [0, 1] (1 = full volume, 0 = silent).
			float fade = 1.0f;
			/// Normalized fade change per second (1 / fadeOutSeconds); 0 = never (instant handled separately).
			float fadeOutPerSec = 0.0f;
		};

		/// @brief Requests a sound. See SetSound and SetSoundWhileLoading.
		/// @param mixerFadeSeconds Fade-in run by the audio mixer, 0 for the entry's own fade run by Update.
		void RequestSound(uint32 soundId, float mixerFadeSeconds);

		/// @brief Moves the current active sound (if any) into the fade-out list.
		void RetireActiveSound();

		/// @brief Crossfades to the pending sound once its stream has opened.
		void StartPendingSoundIfReady();

	private:
		SoundEntryPlayer& m_player;
		IAudio& m_audio;

		// Currently active (fading in / playing) sound.
		ChannelIndex m_activeChannel = InvalidChannel;
		uint32 m_activeSoundId = 0;
		float m_activeBaseVolume = 1.0f;
		/// Normalized fade in [0, 1] of the active sound.
		float m_activeFade = 0.0f;
		/// Normalized fade change per second while fading in (1 / fadeInSeconds); 0 = instant.
		float m_activeFadeInPerSec = 0.0f;

		std::vector<FadingChannel> m_fadingOut;

		// Requested sound whose stream is still opening (0 = none).
		uint32 m_pendingSoundId = 0;
		SoundIndex m_pendingSound = InvalidSound;
		/// Fade-in of the pending sound run by the mixer, in seconds (0 = the entry's fade, run by Update).
		float m_pendingMixerFade = 0.0f;
	};
}
