// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "fake_audio.h"

#include "game_client/sound_entry_player.h"

using namespace mmo;

namespace
{
	void addLoopedEntry(proto_client::SoundManager& sounds, const uint32 id, const uint32 fadeMs)
	{
		auto* entry = sounds.add(id);
		REQUIRE(entry != nullptr);
		entry->add_files("Sound/test.wav");
		entry->set_looped(true);
		entry->set_volume(1.0f);
		entry->set_fade_in_ms(fadeMs);
		entry->set_fade_out_ms(fadeMs);
	}
}

TEST_CASE("CrossfadingSoundLoop crossfades between two sounds", "[crossfading_sound_loop]")
{
	FakeAudio audio;
	proto_client::SoundManager sounds;
	addLoopedEntry(sounds, 1, 1000);
	addLoopedEntry(sounds, 2, 1000);

	SoundEntryPlayer player(audio, sounds);
	CrossfadingSoundLoop loop(player, audio);

	loop.SetSound(1);
	REQUIRE(audio.startedChannels.size() == 1);
	const ChannelIndex channelA = audio.startedChannels[0];

	loop.Update(2.0f);
	CHECK(audio.GetChannelVolume(channelA) == Approx(1.0f));

	loop.SetSound(2);
	REQUIRE(audio.startedChannels.size() == 2);
	const ChannelIndex channelB = audio.startedChannels[1];
	CHECK(loop.GetCurrentSoundId() == 2);

	// Halfway through the crossfade the old sound is at half volume fading out
	// while the new one is at half volume fading in.
	loop.Update(0.5f);
	CHECK(audio.GetChannelVolume(channelA) == Approx(0.5f));
	CHECK(audio.GetChannelVolume(channelB) == Approx(0.5f));

	// After the full fade-out duration the old sound has been stopped.
	loop.Update(1.0f);
	CHECK(audio.stoppedChannels.count(channelA) == 1);
	CHECK(audio.GetChannelVolume(channelB) == Approx(1.0f));
}

TEST_CASE("CrossfadingSoundLoop reclaims a fading-out sound instead of restarting it", "[crossfading_sound_loop]")
{
	FakeAudio audio;
	proto_client::SoundManager sounds;
	addLoopedEntry(sounds, 1, 1000);
	addLoopedEntry(sounds, 2, 1000);

	SoundEntryPlayer player(audio, sounds);
	CrossfadingSoundLoop loop(player, audio);

	// Zone A music plays at full volume.
	loop.SetSound(1);
	loop.Update(2.0f);
	REQUIRE(audio.startedChannels.size() == 1);
	const ChannelIndex channelA = audio.startedChannels[0];

	// Cross into zone B: A fades out while B fades in.
	loop.SetSound(2);
	REQUIRE(audio.startedChannels.size() == 2);
	const ChannelIndex channelB = audio.startedChannels[1];
	loop.Update(0.5f);

	// Quickly cross back into zone A while its music is still fading out. The
	// audible copy must be kept and faded back in, not cut off and restarted.
	loop.SetSound(1);
	CHECK(loop.GetCurrentSoundId() == 1);
	CHECK(audio.stoppedChannels.count(channelA) == 0);
	CHECK(audio.startedChannels.size() == 2);
	CHECK(audio.GetChannelVolume(channelA) == Approx(0.5f));

	// The reclaimed sound fades back up from where it was...
	loop.Update(0.25f);
	CHECK(audio.GetChannelVolume(channelA) == Approx(0.75f));

	// ...while the outgoing sound finishes its fade-out and is stopped.
	loop.Update(1.0f);
	CHECK(audio.GetChannelVolume(channelA) == Approx(1.0f));
	CHECK(audio.stoppedChannels.count(channelB) == 1);
}

TEST_CASE("CrossfadingSoundLoop reclaim with instant fade-in snaps to full volume", "[crossfading_sound_loop]")
{
	FakeAudio audio;
	proto_client::SoundManager sounds;

	// Sound 1 fades out over a second but has no fade-in configured.
	auto* entry = sounds.add(1);
	REQUIRE(entry != nullptr);
	entry->add_files("Sound/test.wav");
	entry->set_looped(true);
	entry->set_volume(0.8f);
	entry->set_fade_in_ms(0);
	entry->set_fade_out_ms(1000);
	addLoopedEntry(sounds, 2, 1000);

	SoundEntryPlayer player(audio, sounds);
	CrossfadingSoundLoop loop(player, audio);

	loop.SetSound(1);
	REQUIRE(audio.startedChannels.size() == 1);
	const ChannelIndex channelA = audio.startedChannels[0];
	loop.Update(2.0f);

	loop.SetSound(2);
	loop.Update(0.5f);

	loop.SetSound(1);
	CHECK(loop.GetCurrentSoundId() == 1);
	CHECK(audio.stoppedChannels.count(channelA) == 0);

	// Instant fade-in: the reclaimed channel returns to its base volume right away.
	CHECK(audio.GetChannelVolume(channelA) == Approx(0.8f));
}

TEST_CASE("CrossfadingSoundLoop starts a new sound only once its stream has opened", "[crossfading_sound_loop]")
{
	FakeAudio audio;
	proto_client::SoundManager sounds;
	addLoopedEntry(sounds, 1, 1000);
	addLoopedEntry(sounds, 2, 1000);

	SoundEntryPlayer player(audio, sounds);
	CrossfadingSoundLoop loop(player, audio);

	loop.SetSound(1);
	REQUIRE(audio.startedChannels.size() == 1);
	const ChannelIndex channelA = audio.startedChannels[0];
	loop.Update(2.0f);

	// Sound 2 is still opening: nothing starts and sound 1 keeps playing at full volume.
	const SoundIndex streamB = audio.GetNextSoundIndex();
	audio.loadingSounds.insert(streamB);
	loop.SetSound(2);
	CHECK(loop.GetCurrentSoundId() == 2);
	loop.Update(0.5f);
	CHECK(audio.startedChannels.size() == 1);
	CHECK(audio.GetChannelVolume(channelA) == Approx(1.0f));

	// Asking again while it opens does not open a second copy.
	loop.SetSound(2);
	CHECK(audio.GetNextSoundIndex() == streamB + 1);

	// Once open, the crossfade runs as usual.
	audio.loadingSounds.erase(streamB);
	loop.Update(0.0f);
	REQUIRE(audio.startedChannels.size() == 2);
	const ChannelIndex channelB = audio.startedChannels[1];
	loop.Update(0.5f);
	CHECK(audio.GetChannelVolume(channelA) == Approx(0.5f));
	CHECK(audio.GetChannelVolume(channelB) == Approx(0.5f));
}

TEST_CASE("CrossfadingSoundLoop drops an opening sound that is no longer wanted", "[crossfading_sound_loop]")
{
	FakeAudio audio;
	proto_client::SoundManager sounds;
	addLoopedEntry(sounds, 1, 1000);
	addLoopedEntry(sounds, 2, 1000);

	SoundEntryPlayer player(audio, sounds);
	CrossfadingSoundLoop loop(player, audio);

	loop.SetSound(1);
	REQUIRE(audio.startedChannels.size() == 1);
	const ChannelIndex channelA = audio.startedChannels[0];
	loop.Update(2.0f);

	// Back in zone 1 before zone 2's stream opened: sound 1 never fades and sound 2 never plays.
	const SoundIndex streamB = audio.GetNextSoundIndex();
	audio.loadingSounds.insert(streamB);
	loop.SetSound(2);
	loop.SetSound(1);
	CHECK(loop.GetCurrentSoundId() == 1);

	audio.loadingSounds.erase(streamB);
	loop.Update(1.0f);
	CHECK(audio.startedChannels.size() == 1);
	CHECK(audio.stoppedChannels.count(channelA) == 0);
	CHECK(audio.GetChannelVolume(channelA) == Approx(1.0f));
}

TEST_CASE("CrossfadingSoundLoop leaves the fade-in to the mixer while loading", "[crossfading_sound_loop]")
{
	FakeAudio audio;
	proto_client::SoundManager sounds;
	addLoopedEntry(sounds, 1, 1000);

	SoundEntryPlayer player(audio, sounds);
	CrossfadingSoundLoop loop(player, audio);

	const SoundIndex stream = audio.GetNextSoundIndex();
	audio.loadingSounds.insert(stream);
	loop.SetSoundWhileLoading(1, 2.0f);
	CHECK(audio.startedChannels.empty());

	audio.loadingSounds.erase(stream);
	loop.Update(0.0f);
	REQUIRE(audio.startedChannels.size() == 1);
	const ChannelIndex channel = audio.startedChannels[0];
	REQUIRE(audio.fades.size() == 1);
	CHECK(audio.fades[0].channel == channel);
	CHECK(audio.fades[0].from == Approx(0.0f));
	CHECK(audio.fades[0].to == Approx(1.0f));
	CHECK(audio.fades[0].seconds == Approx(2.0f));
	CHECK_FALSE(audio.fades[0].stopWhenDone);
	CHECK(audio.GetChannelVolume(channel) == Approx(1.0f));

	// The zone update asks for the same sound once the world is there: it simply plays on
	loop.SetSound(1);
	loop.Update(0.5f);
	CHECK(audio.startedChannels.size() == 1);
	CHECK(audio.fades.size() == 1);
	CHECK(audio.GetChannelVolume(channel) == Approx(1.0f));
}

TEST_CASE("SoundEntryPlayer ends a music fade early when something else is heard", "[sound_entry_player]")
{
	FakeAudio audio;
	proto_client::SoundManager sounds;
	SoundEntryPlayer player(audio, sounds);

	// Nothing fades yet
	player.FinishMusicFade(2.0f, 1000);
	CHECK(audio.fades.empty());

	player.FadeOutMusic(5, 12.0f, 1000);
	REQUIRE(audio.fades.size() == 1);
	CHECK(audio.fades[0].channel == 5);
	CHECK(audio.fades[0].seconds == Approx(12.0f));
	CHECK(audio.fades[0].stopWhenDone);

	// A quarter in: goes on from three quarters of the volume, without a jump
	player.FinishMusicFade(2.0f, 4000);
	REQUIRE(audio.fades.size() == 2);
	CHECK(audio.fades[1].channel == 5);
	CHECK(audio.fades[1].from == Approx(0.75f));
	CHECK(audio.fades[1].to == Approx(0.0f));
	CHECK(audio.fades[1].seconds == Approx(2.0f));
	CHECK(audio.fades[1].stopWhenDone);

	// Only once
	player.FinishMusicFade(2.0f, 4500);
	CHECK(audio.fades.size() == 2);
}

TEST_CASE("SoundEntryPlayer leaves the channel alone once the music has faded out", "[sound_entry_player]")
{
	FakeAudio audio;
	proto_client::SoundManager sounds;
	SoundEntryPlayer player(audio, sounds);

	player.FadeOutMusic(5, 12.0f, 1000);
	player.FinishMusicFade(2.0f, 14000);
	CHECK(audio.fades.size() == 1);
}
