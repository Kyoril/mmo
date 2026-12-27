// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "fake_audio.h"
#include "fake_water_source.h"

#include "game_client/sound_entry_player.h"
#include "game_client/water_ambience.h"

#include <algorithm>
#include <cmath>

using namespace mmo;

namespace
{
	constexpr uint32 CalmEntry = 1;
	constexpr uint32 FastEntry = 2;
	constexpr uint32 SwimEntry = 3;
	constexpr uint32 ShoreEntry = 4;
	constexpr uint32 UnderwaterEntry = 5;

	constexpr float EntryVolume = 0.8f;
	constexpr float FrameSeconds = 0.05f;
	constexpr uint32 Seed = 1234;

	const char* const CalmFile = "Sound/Ambience/Water/RiverCalm.wav";
	const char* const FastFile = "Sound/Ambience/Water/RiverFast.wav";
	const char* const SwimFile = "Sound/Ambience/Water/Swim.wav";
	const char* const ShoreFile = "Sound/Ambience/Water/Shore.wav";
	const char* const UnderwaterFile = "Sound/Ambience/Water/Underwater.wav";

	void AddEntry(proto_client::SoundManager& sounds, const uint32 id, const char* file)
	{
		auto* entry = sounds.add(id);
		REQUIRE(entry != nullptr);
		entry->add_files(file);
		entry->set_looped(true);
		entry->set_is_3d(false);
		entry->set_stream(true);
		entry->set_category(static_cast<proto_client::SoundEntryCategory>(2));
		entry->set_volume(EntryVolume);
	}

	/// Sound entries 1 calm, 2 fast, 3 swim, 4 shore.
	struct Fixture
	{
		FakeAudio audio;
		proto_client::SoundManager sounds;
		std::unique_ptr<SoundEntryPlayer> player;
		std::unique_ptr<WaterAmbience> ambience;

		Fixture()
		{
			AddEntry(sounds, CalmEntry, CalmFile);
			AddEntry(sounds, FastEntry, FastFile);
			AddEntry(sounds, SwimEntry, SwimFile);
			AddEntry(sounds, ShoreEntry, ShoreFile);
			AddEntry(sounds, UnderwaterEntry, UnderwaterFile);
			player = std::make_unique<SoundEntryPlayer>(audio, sounds);
			ambience = std::make_unique<WaterAmbience>(*player, audio, Seed);
		}

		void Run(const IWaterAmbienceSource& source, const float seconds, const bool swimming = false, const uint32 swimType = 0, const bool submerged = false, const uint32 submergedType = 0)
		{
			const int frames = static_cast<int>(seconds / FrameSeconds + 0.5f);
			for (int i = 0; i < frames; ++i)
			{
				ambience->Update(source, Vector3::Zero, swimming, swimType, submerged, submergedType, FrameSeconds);
			}
		}

		/// Channel the given file was started on, or InvalidChannel.
		ChannelIndex ChannelOf(const char* file) const
		{
			const auto it = std::find(audio.playedFiles.begin(), audio.playedFiles.end(), String(file));
			if (it == audio.playedFiles.end())
			{
				return InvalidChannel;
			}

			return audio.startedChannels[static_cast<size_t>(it - audio.playedFiles.begin())];
		}
	};

	WaterAmbienceSounds RiverProfile(const float volume = 1.0f)
	{
		WaterAmbienceSounds sounds;
		sounds.profile.waterType = 1;
		sounds.profile.range = 40.0f;
		sounds.calmSound = CalmEntry;
		sounds.fastSound = FastEntry;
		sounds.swimSound = SwimEntry;
		sounds.volume = volume;
		return sounds;
	}

	WaterSample Dry()
	{
		return WaterSample();
	}
}

TEST_CASE("a bed voice starts within its loop without waiting for the file", "[water_ambience]")
{
	Fixture f;
	f.audio.soundLength = 30.0f;
	f.ambience->SetProfiles({ RiverProfile() });

	const FakeWaterSource source([](const float x, float)
	{
		return x > 5.0f ? MakeWater(1, 0.0f) : Dry();
	});
	f.Run(source, 1.0f);

	const ChannelIndex calm = f.ChannelOf(CalmFile);
	REQUIRE(calm != InvalidChannel);
	CHECK(f.audio.GetChannelPlaybackPosition(calm) > 0.0f);

	// Asking for the length waits for the file, and used to open it a second time
	CHECK(f.audio.lengthQueries == 0);
	CHECK(std::count(f.audio.createdFiles.begin(), f.audio.createdFiles.end(), String(CalmFile)) == 1);
}

TEST_CASE("river on the left starts one calm voice to the left", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile() });

	const FakeWaterSource source([](const float x, float)
	{
		return x < -10.0f ? MakeWater(1, 0.0f) : Dry();
	});

	f.Run(source, 1.0f);

	REQUIRE(f.audio.startedChannels.size() == 1);
	CHECK(f.audio.playedFiles[0] == CalmFile);
	CHECK(f.audio.channelPositions[f.audio.startedChannels[0]].x < 0.0f);

	const auto voices = f.ambience->GetVoices();
	REQUIRE(voices.size() == 1);
	CHECK(voices[0].soundEntryId == CalmEntry);

	// The direction keeps its magnitude (the focus): no normalisation.
	const Vector3& direction = f.ambience->GetSmoothedFields()[0].direction;
	CHECK(voices[0].position.x == Approx(direction.x * water_ambience::VirtualDistance).margin(0.01f));
	CHECK(voices[0].position.x < -0.5f * water_ambience::VirtualDistance);
}

TEST_CASE("fast flow crossfades to the fast loop", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile() });

	const FakeWaterSource source([](float, float)
	{
		return MakeWater(1, 0.0f, 1.0f);
	});

	f.Run(source, 3.0f);

	const ChannelIndex fast = f.ChannelOf(FastFile);
	REQUIRE(fast != InvalidChannel);
	const ChannelIndex calm = f.ChannelOf(CalmFile);

	const float fastVolume = f.audio.GetChannelVolume(fast);
	const float calmVolume = calm == InvalidChannel ? 0.0f : f.audio.GetChannelVolume(calm);
	CHECK(fastVolume > calmVolume);

	const float level = f.ambience->GetSmoothedFields()[0].level;
	CHECK(level > 0.5f);
	const float expected = level * level * EntryVolume * EntryVolume;
	CHECK(calmVolume * calmVolume + fastVolume * fastVolume == Approx(expected).epsilon(0.05));
}

TEST_CASE("smoothing has no step", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile() });

	bool water = false;
	const FakeWaterSource source([&water](float, float)
	{
		return water ? MakeWater(1, 0.0f) : Dry();
	});

	f.Run(source, 1.0f);
	CHECK(f.ambience->GetSmoothedFields()[0].level == 0.0f);

	water = true;

	// The next scan happens within one scan interval; the first frame that sees the water
	// must only move part of the way.
	float level = 0.0f;
	for (int i = 0; i < 10 && level <= 0.0f; ++i)
	{
		f.ambience->Update(source, Vector3::Zero, false, 0, false, 0, FrameSeconds);
		level = f.ambience->GetSmoothedFields()[0].level;
	}

	CHECK(level > 0.0f);
	CHECK(level < 0.2f);
}

TEST_CASE("voice survives a short silence", "[water_ambience]")
{
	// A quiet profile drops below the audible threshold quickly, so the silence below is
	// mostly time spent under the threshold rather than time spent fading out.
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile(0.01f) });

	bool water = true;
	const FakeWaterSource source([&water](const float x, float)
	{
		return water && x < -10.0f ? MakeWater(1, 0.0f) : Dry();
	});

	f.Run(source, 2.0f);
	REQUIRE(f.audio.startedChannels.size() == 1);

	water = false;
	f.Run(source, 2.0f);
	CHECK(f.audio.GetChannelVolume(f.audio.startedChannels[0]) <= 0.001f);

	water = true;
	f.Run(source, 1.0f);

	CHECK(f.audio.startedChannels.size() == 1);
	CHECK(f.audio.stoppedChannels.empty());
}

TEST_CASE("voice stops after the hold time", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile(0.01f) });

	bool water = true;
	const FakeWaterSource source([&water](const float x, float)
	{
		return water && x < -10.0f ? MakeWater(1, 0.0f) : Dry();
	});

	f.Run(source, 2.0f);
	REQUIRE(f.audio.startedChannels.size() == 1);
	const ChannelIndex channel = f.audio.startedChannels[0];

	water = false;
	f.Run(source, 1.5f);
	CHECK(f.audio.stoppedChannels.count(channel) == 0);

	f.Run(source, 3.0f);
	CHECK(f.audio.stoppedChannels.count(channel) == 1);
	CHECK(f.ambience->GetVoices().empty());
}

TEST_CASE("surrounded widens the spread", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile() });

	const FakeWaterSource source([](float, float)
	{
		return MakeWater(1, 0.0f);
	});

	f.Run(source, 1.0f);

	const ChannelIndex calm = f.ChannelOf(CalmFile);
	REQUIRE(calm != InvalidChannel);
	CHECK(f.audio.GetChannelSpread(calm) > 160.0f);
	CHECK(f.audio.GetChannelSpread(calm) <= water_ambience::MaxSpread);
}

TEST_CASE("one-sided water keeps the spread narrow", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile() });

	const FakeWaterSource source([](const float x, float)
	{
		return x < -10.0f ? MakeWater(1, 0.0f) : Dry();
	});

	f.Run(source, 1.0f);

	const ChannelIndex calm = f.ChannelOf(CalmFile);
	REQUIRE(calm != InvalidChannel);
	CHECK(f.audio.GetChannelSpread(calm) < water_ambience::MaxSpread);
	CHECK(f.audio.GetChannelSpread(calm) >= water_ambience::MinSpread);
}

TEST_CASE("swim layer fades in while swimming", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile() });

	const FakeWaterSource source([](float, float)
	{
		return Dry();
	});

	f.Run(source, 0.25f, true, 1);

	const ChannelIndex swim = f.ChannelOf(SwimFile);
	REQUIRE(swim != InvalidChannel);
	const float volume = f.audio.GetChannelVolume(swim);
	CHECK(volume > 0.3f * EntryVolume);
	CHECK(volume < 0.8f * EntryVolume);

	// Leaving the water fades it out and stops it.
	f.Run(source, 1.0f, false, 0);
	CHECK(f.audio.stoppedChannels.count(swim) == 1);
}

TEST_CASE("missing swim sound is silent", "[water_ambience]")
{
	Fixture f;
	WaterAmbienceSounds profile = RiverProfile();
	profile.swimSound = 0;
	f.ambience->SetProfiles({ profile });

	const FakeWaterSource source([](float, float)
	{
		return Dry();
	});

	f.Run(source, 1.0f, true, 1);

	CHECK(f.audio.startedChannels.empty());
}

TEST_CASE("shared sound entries never run two voices", "[water_ambience]")
{
	Fixture f;
	WaterAmbienceSounds ocean = RiverProfile();
	ocean.profile.waterType = 2;
	ocean.fastSound = 0;
	f.ambience->SetProfiles({ RiverProfile(), ocean });

	const FakeWaterSource source([](const float x, float)
	{
		return x < 0.0f ? MakeWater(1, 0.0f) : MakeWater(2, 0.0f);
	});

	f.Run(source, 2.0f);

	CHECK(std::count(f.audio.playedFiles.begin(), f.audio.playedFiles.end(), String(CalmFile)) == 1);
	CHECK(f.ambience->GetVoices().size() == 1);
}

TEST_CASE("a shared bed entry glides between its profiles", "[water_ambience]")
{
	Fixture f;
	WaterAmbienceSounds left = RiverProfile();
	left.fastSound = 0;
	WaterAmbienceSounds right = left;
	right.profile.waterType = 2;
	f.ambience->SetProfiles({ left, right });

	// Loud water to the left and quiet (deep) water to the right; over time the left water
	// sinks and the right water rises, swapping which profile is louder.
	constexpr float DeepSurface = -35.0f;
	float blend = 0.0f;
	const FakeWaterSource source([&blend](const float x, float)
	{
		if (x < -10.0f && x > -22.0f)
		{
			return MakeWater(1, blend * DeepSurface);
		}

		if (x > 10.0f && x < 22.0f)
		{
			return MakeWater(2, (1.0f - blend) * DeepSurface);
		}

		return Dry();
	});

	f.Run(source, 2.0f);

	auto voices = f.ambience->GetVoices();
	REQUIRE(voices.size() == 1);
	CHECK(voices[0].soundEntryId == CalmEntry);
	float lastX = voices[0].position.x;
	CHECK(lastX < 0.0f);

	float largestStep = 0.0f;
	constexpr int SwapFrames = 160;
	for (int frame = 0; frame < SwapFrames + 60; ++frame)
	{
		blend = std::min(1.0f, static_cast<float>(frame + 1) / SwapFrames);
		f.ambience->Update(source, Vector3::Zero, false, 0, false, 0, FrameSeconds);

		voices = f.ambience->GetVoices();
		REQUIRE(voices.size() == 1);
		largestStep = std::max(largestStep, std::abs(voices[0].position.x - lastX));
		lastX = voices[0].position.x;
	}

	CHECK(largestStep < 1.0f);
	CHECK(lastX > 0.0f);
	CHECK(std::count(f.audio.playedFiles.begin(), f.audio.playedFiles.end(), String(CalmFile)) == 1);
}

TEST_CASE("opposite shared beds glide through the ear and widen", "[water_ambience]")
{
	Fixture f;
	WaterAmbienceSounds left = RiverProfile();
	left.fastSound = 0;
	WaterAmbienceSounds right = left;
	right.profile.waterType = 2;
	f.ambience->SetProfiles({ left, right });

	// Two flat bands, mirror images of each other at the swap's midpoint. The left band
	// walks out of range while the right band walks in, so the voice crosses from left to
	// right with the candidates pointing exactly opposite halfway through.
	constexpr float Width = 12.0f;
	float blend = 0.0f;
	const FakeWaterSource source([&blend](const float x, float)
	{
		const float leftInner = 10.0f + 35.0f * blend;
		const float rightInner = 45.0f - 35.0f * blend;
		if (x < -leftInner && x > -leftInner - Width)
		{
			return MakeWater(1, 0.0f);
		}

		if (x > rightInner && x < rightInner + Width)
		{
			return MakeWater(2, 0.0f);
		}

		return Dry();
	});

	const Vector3 ear(0.0f, 1.6f, 0.0f);
	for (int frame = 0; frame < 40; ++frame)
	{
		f.ambience->Update(source, ear, false, 0, false, 0, FrameSeconds);
	}

	auto voices = f.ambience->GetVoices();
	REQUIRE(voices.size() == 1);
	float lastX = voices[0].position.x;
	CHECK(lastX < 0.0f);

	float largestStep = 0.0f;
	bool crossedEar = false;
	constexpr int SwapFrames = 200;
	for (int frame = 0; frame < SwapFrames + 60; ++frame)
	{
		blend = std::min(1.0f, static_cast<float>(frame + 1) / SwapFrames);
		f.ambience->Update(source, ear, false, 0, false, 0, FrameSeconds);

		voices = f.ambience->GetVoices();
		REQUIRE(voices.size() == 1);
		const float x = voices[0].position.x;
		largestStep = std::max(largestStep, std::abs(x - lastX));
		lastX = x;

		if (std::abs(x) < 0.5f)
		{
			crossedEar = true;
			CHECK(voices[0].spread > 160.0f);
		}
	}

	CHECK(crossedEar);
	CHECK(largestStep < 1.0f);
	CHECK(lastX > 0.0f);
}

TEST_CASE("no profiles means no work", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({});

	const FakeWaterSource source([](float, float)
	{
		return MakeWater(1, 0.0f, 0.5f);
	});

	f.Run(source, 1.0f, true, 1);

	CHECK(f.audio.startedChannels.empty());
	CHECK(f.ambience->GetVoices().empty());
}

TEST_CASE("destroying the ambience stops its voices", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile() });

	const FakeWaterSource source([](float, float)
	{
		return MakeWater(1, 0.0f);
	});

	f.Run(source, 0.5f, true, 1);
	REQUIRE_FALSE(f.audio.startedChannels.empty());

	f.ambience.reset();
	CHECK(f.audio.stoppedChannels.size() == f.audio.startedChannels.size());
}

TEST_CASE("spread follows the focus within the stereo-safe range", "[water_ambience]")
{
	CHECK(water_ambience::MaxSpread <= 180.0f);
	CHECK(water_ambience::SpreadFromFocus(0.0f) == Approx(water_ambience::MaxSpread));
	CHECK(water_ambience::SpreadFromFocus(water_ambience::WideFocus) == Approx(water_ambience::MaxSpread));
	CHECK(water_ambience::SpreadFromFocus(water_ambience::NarrowFocus) == Approx(water_ambience::MinSpread));
	CHECK(water_ambience::SpreadFromFocus(1.0f) == Approx(water_ambience::MinSpread));

	// A riverbank (water on one side) scans at a focus of about 0.7: close to the narrow end.
	CHECK(water_ambience::SpreadFromFocus(0.7f) < water_ambience::MinSpread + 0.15f * (water_ambience::MaxSpread - water_ambience::MinSpread));

	// Monotonic: more focus never widens the voice.
	float last = water_ambience::SpreadFromFocus(0.0f);
	for (int i = 1; i <= 20; ++i)
	{
		const float spread = water_ambience::SpreadFromFocus(static_cast<float>(i) / 20.0f);
		CHECK(spread <= last);
		last = spread;
	}
}

TEST_CASE("one-sided river gets the narrowest spread", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile() });

	// A narrow strip of water straight to the left.
	const FakeWaterSource source([](const float x, const float z)
	{
		return x < -10.0f && std::abs(z) < 4.0f ? MakeWater(1, 0.0f) : Dry();
	});

	f.Run(source, 2.0f);

	REQUIRE(f.ambience->GetSmoothedFields()[0].GetFocus() > water_ambience::NarrowFocus);

	const ChannelIndex calm = f.ChannelOf(CalmFile);
	REQUIRE(calm != InvalidChannel);
	CHECK(f.audio.GetChannelSpread(calm) == Approx(water_ambience::MinSpread).margin(0.01f));
}

TEST_CASE("water on the other side starts from its own direction", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile() });

	bool rightSide = false;
	bool water = true;
	const FakeWaterSource source([&](const float x, float)
	{
		if (!water)
		{
			return Dry();
		}

		return (rightSide ? x > 10.0f : x < -10.0f) ? MakeWater(1, 0.0f) : Dry();
	});

	f.Run(source, 2.0f);
	REQUIRE(f.audio.startedChannels.size() == 1);
	const ChannelIndex left = f.audio.startedChannels[0];
	CHECK(f.audio.channelPositions[left].x < 0.0f);

	// Leave the river until its voice has stopped.
	water = false;
	for (int frame = 0; frame < 400 && f.audio.stoppedChannels.count(left) == 0; ++frame)
	{
		f.ambience->Update(source, Vector3::Zero, false, 0, false, 0, FrameSeconds);
	}
	REQUIRE(f.audio.stoppedChannels.count(left) == 1);
	REQUIRE(f.ambience->GetVoices().empty());

	// New water on the right: the very first audible frame already places the voice right.
	water = true;
	rightSide = true;
	bool heard = false;
	for (int frame = 0; frame < 40 && !heard; ++frame)
	{
		f.ambience->Update(source, Vector3::Zero, false, 0, false, 0, FrameSeconds);

		const auto voices = f.ambience->GetVoices();
		if (!voices.empty())
		{
			heard = true;
			CHECK(voices[0].position.x > 0.0f);
		}
	}

	REQUIRE(heard);
	REQUIRE(f.audio.startedChannels.size() == 2);
	CHECK(f.audio.channelPositions[f.audio.startedChannels[1]].x > 0.0f);
}

TEST_CASE("ambience range is clamped to the maximum", "[water_ambience]")
{
	Fixture f;
	WaterAmbienceSounds profile = RiverProfile();
	profile.profile.range = 500.0f;
	f.ambience->SetProfiles({ profile });

	float farthest = 0.0f;
	const FakeWaterSource source([&farthest](const float x, const float z)
	{
		farthest = std::max(farthest, std::sqrt(x * x + z * z));
		return Dry();
	});

	f.Run(source, 0.1f);

	CHECK(farthest > 0.0f);
	CHECK(farthest <= water_ambience::MaxRange);
}

TEST_CASE("swim-only profile plays its swim layer but no bed", "[water_ambience]")
{
	Fixture f;
	WaterAmbienceSounds profile = RiverProfile();
	profile.calmSound = 0;
	profile.fastSound = 0;
	f.ambience->SetProfiles({ profile });

	const FakeWaterSource source([](float, float)
	{
		return MakeWater(1, 0.0f, 0.5f);
	});

	f.Run(source, 1.0f, true, 1);

	REQUIRE(f.audio.startedChannels.size() == 1);
	CHECK(f.audio.playedFiles[0] == SwimFile);

	const auto voices = f.ambience->GetVoices();
	REQUIRE(voices.size() == 1);
	CHECK(voices[0].soundEntryId == SwimEntry);
}

TEST_CASE("bed voices and the swim layer play at raised priority", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile() });

	const FakeWaterSource source([](float, float)
	{
		return MakeWater(1, 0.0f);
	});

	f.Run(source, 1.0f, true, 1);

	const ChannelIndex calm = f.ChannelOf(CalmFile);
	const ChannelIndex swim = f.ChannelOf(SwimFile);
	REQUIRE(calm != InvalidChannel);
	REQUIRE(swim != InvalidChannel);
	CHECK(f.audio.channelPriorities[calm] == Approx(water_ambience::VoicePriority));
	CHECK(f.audio.channelPriorities[swim] == Approx(water_ambience::VoicePriority));
	CHECK(water_ambience::VoicePriority > 1.0f);

	// Ordinary entries keep the default priority.
	const ChannelIndex plain = f.player->PlayEntry(ShoreEntry);
	CHECK(f.audio.channelPriorities[plain] == Approx(1.0f));
}

TEST_CASE("underwater layer replaces the swim layer while submerged", "[water_ambience]")
{
	Fixture f;
	WaterAmbienceSounds profile = RiverProfile();
	profile.underwaterSound = UnderwaterEntry;
	f.ambience->SetProfiles({ profile });

	const FakeWaterSource source([](float, float)
	{
		return Dry();
	});

	// Swimming at the surface: only the swim layer.
	f.Run(source, 1.0f, true, 1);
	const ChannelIndex swim = f.ChannelOf(SwimFile);
	REQUIRE(swim != InvalidChannel);
	CHECK(f.audio.GetChannelVolume(swim) == Approx(EntryVolume));
	CHECK(f.ChannelOf(UnderwaterFile) == InvalidChannel);

	// Diving: the underwater layer fades in while the swim layer fades out.
	f.Run(source, 0.2f, true, 1, true, 1);
	const ChannelIndex underwater = f.ChannelOf(UnderwaterFile);
	REQUIRE(underwater != InvalidChannel);
	CHECK(f.audio.GetChannelVolume(underwater) > 0.0f);
	CHECK(f.audio.GetChannelVolume(underwater) < EntryVolume);
	CHECK(f.audio.GetChannelVolume(swim) < EntryVolume);

	f.Run(source, 0.6f, true, 1, true, 1);
	CHECK(f.audio.GetChannelVolume(underwater) == Approx(EntryVolume));
	CHECK(f.audio.stoppedChannels.count(swim) == 1);
}

TEST_CASE("surfacing fades the underwater layer out and brings the swim layer back", "[water_ambience]")
{
	Fixture f;
	WaterAmbienceSounds profile = RiverProfile();
	profile.underwaterSound = UnderwaterEntry;
	f.ambience->SetProfiles({ profile });

	const FakeWaterSource source([](float, float)
	{
		return Dry();
	});

	f.Run(source, 1.5f, true, 1, true, 1);
	const ChannelIndex underwater = f.ChannelOf(UnderwaterFile);
	REQUIRE(underwater != InvalidChannel);
	CHECK(f.audio.GetChannelVolume(underwater) == Approx(EntryVolume));

	// Surfacing while still swimming.
	f.Run(source, 0.2f, true, 1, false, 0);
	CHECK(f.audio.GetChannelVolume(underwater) < EntryVolume);
	CHECK(f.audio.GetChannelVolume(underwater) > 0.0f);

	f.Run(source, 0.4f, true, 1, false, 0);
	CHECK(f.audio.stoppedChannels.count(underwater) == 1);

	f.Run(source, 0.6f, true, 1, false, 0);
	const ChannelIndex swim = f.ChannelOf(SwimFile);
	REQUIRE(swim != InvalidChannel);
	CHECK(f.audio.GetChannelVolume(swim) == Approx(EntryVolume));
}

TEST_CASE("submerged without an underwater sound keeps the swim layer", "[water_ambience]")
{
	Fixture f;
	f.ambience->SetProfiles({ RiverProfile() });

	const FakeWaterSource source([](float, float)
	{
		return Dry();
	});

	f.Run(source, 1.5f, true, 1, true, 1);

	const ChannelIndex swim = f.ChannelOf(SwimFile);
	REQUIRE(swim != InvalidChannel);
	CHECK(f.audio.GetChannelVolume(swim) == Approx(EntryVolume));
	CHECK(f.audio.stoppedChannels.count(swim) == 0);
	CHECK(f.ChannelOf(UnderwaterFile) == InvalidChannel);
}
