// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "assets/archive.h"
#include "assets/asset_registry.h"
#include "assets/shared_memory_stream.h"
#include "fmod_audio/fmod_audio.h"

#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

using namespace mmo;

namespace
{
	const char* const LoopFile = "Loop.wav";
	const char* const ShotFile = "Shot.wav";
	const char* const BrokenFile = "Broken.wav";

	constexpr float LoopSeconds = 20.0f;

	/// A silent mono wave file of the given length.
	String MakeWave(const float seconds)
	{
		constexpr uint32 SampleRate = 8000;
		const uint32 dataSize = static_cast<uint32>(seconds * SampleRate) * 2;

		String wave;
		const auto number = [&wave](const uint32 value, const int bytes)
		{
			for (int i = 0; i < bytes; ++i)
			{
				wave.push_back(static_cast<char>((value >> (8 * i)) & 0xFF));
			}
		};

		wave += "RIFF";
		number(36 + dataSize, 4);
		wave += "WAVEfmt ";
		number(16, 4);				// size of this chunk
		number(1, 2);				// PCM
		number(1, 2);				// channels
		number(SampleRate, 4);
		number(SampleRate * 2, 4);	// bytes per second
		number(2, 2);				// bytes per sample
		number(16, 2);				// bits per sample
		wave += "data";
		number(dataSize, 4);
		wave.resize(wave.size() + dataSize, '\0');
		return wave;
	}

	/// Files in memory. While the gate is closed, whoever opens the loop or the broken file waits, like on a slow disk.
	class GatedArchive final : public IArchive
	{
	public:
		GatedArchive()
		{
			m_files[LoopFile] = std::make_shared<const String>(MakeWave(LoopSeconds));
			m_files[ShotFile] = std::make_shared<const String>(MakeWave(LoopSeconds));
			m_files[BrokenFile] = std::make_shared<const String>("this is not a sound");
		}

		void SetGateOpen(const bool open)
		{
			{
				std::unique_lock lock{ m_mutex };
				m_gateOpen = open;
			}
			m_gateChanged.notify_all();
		}

		void Load() override {}
		void Unload() override {}
		bool RemoveFile(const std::string&) override { return false; }
		const std::string& GetName() const override { return m_name; }
		ArchiveMode GetMode() const override { return ArchiveMode::ReadOnly; }

		std::unique_ptr<std::istream> Open(const std::string& filename) override
		{
			if (filename != ShotFile)
			{
				// The limit turns a call that loads on the test's own thread into a failure instead of a deadlock
				std::unique_lock lock{ m_mutex };
				m_gateChanged.wait_for(lock, std::chrono::seconds(5), [this] { return m_gateOpen; });
			}

			return std::make_unique<SharedMemoryStream>(m_files.at(filename));
		}

		void EnumerateFiles(std::vector<std::string>& files) override
		{
			for (const auto& [name, content] : m_files)
			{
				files.push_back(name);
			}
		}

	private:
		std::string m_name = "gated";
		std::map<std::string, std::shared_ptr<const String>> m_files;
		std::mutex m_mutex;
		std::condition_variable m_gateChanged;
		bool m_gateOpen = true;
	};

	/// The real FMOD audio, mixing without an audio device.
	struct Fixture
	{
		std::shared_ptr<GatedArchive> archive = std::make_shared<GatedArchive>();
		std::unique_ptr<FMODAudio> audio;

		Fixture()
		{
			AssetRegistry::AddArchive(archive);
			audio = std::make_unique<FMODAudio>(false);
			audio->Create();
		}

		~Fixture()
		{
			archive->SetGateOpen(true);

			// Many tests end while a loop plays, loads or rewinds, where FMOD can deadlock. A hang here is a real one.
			audio.reset();
			AssetRegistry::Destroy();
		}

		FMODChannelInstance& Channel(const ChannelIndex channel) const
		{
			return *static_cast<FMODChannelInstance*>(audio->GetChannelInstance(channel));
		}

		/// Number of channels FMOD plays, whether or not FMODAudio knows of them.
		int PlayingChannels(const SoundIndex sound) const
		{
			FMOD::System* system = nullptr;
			REQUIRE(static_cast<FMODSoundInstance*>(audio->GetSoundInstance(sound))->GetFMODSound()->getSystemObject(&system) == FMOD_OK);

			int playing = 0;
			REQUIRE(system->getChannelsPlaying(&playing, nullptr) == FMOD_OK);
			return playing;
		}

		/// Runs frames until the condition holds. The limit is far above what a loaded machine needs.
		template<typename Condition>
		bool UpdateUntil(const Condition& condition) const
		{
			const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(10);
			while (!condition())
			{
				if (std::chrono::steady_clock::now() > limit)
				{
					return false;
				}

				audio->Update(Vector3::Zero, 0.0f);
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}

			return true;
		}

		bool WaitForStart(const ChannelIndex channel) const
		{
			return UpdateUntil([&] { return Channel(channel).GetFMODChannel() != nullptr; });
		}
	};
}

TEST_CASE("A loop started while its file loads begins with everything set in the meantime", "[fmod_audio]")
{
	const SoundType type = GENERATE(SoundType::SoundLooped3D, SoundType::StreamLooped3D);

	Fixture f;
	f.archive->SetGateOpen(false);

	// None of these calls may wait for the file
	const SoundIndex sound = f.audio->CreateSound(LoopFile, type);
	ChannelIndex channel = InvalidChannel;
	f.audio->PlaySound3D(sound, &channel, Vector3(1.0f, 2.0f, 3.0f), 5.0f, 40.0f, 2.0f, SoundCategory::Ambience);
	REQUIRE(f.audio->IsSoundLoading(sound));
	REQUIRE(channel != InvalidChannel);

	IChannelInstance* instance = f.audio->GetChannelInstance(channel);
	instance->SetVolume(0.25f);
	instance->SetPitch(1.5f);
	instance->Set3DSpread(90.0f);
	instance->SetPlaybackPosition(LoopSeconds + 15.0f);
	f.audio->Set3DPosition(channel, Vector3(4.0f, 5.0f, 6.0f));
	CHECK(instance->GetVolume() == Approx(0.25f));
	CHECK(instance->GetPitch() == Approx(1.5f));

	f.audio->Update(Vector3::Zero, 0.0f);
	CHECK(f.PlayingChannels(sound) == 0);

	f.archive->SetGateOpen(true);
	REQUIRE(f.WaitForStart(channel));

	FMOD::Channel* playing = f.Channel(channel).GetFMODChannel();
	FMOD_VECTOR position;
	float minDistance = 0.0f, maxDistance = 0.0f, volume = 0.0f, pitch = 0.0f, spread = 0.0f;
	FMOD_MODE mode = FMOD_DEFAULT;
	int loops = 0;
	bool paused = true;
	playing->get3DAttributes(&position, nullptr);
	playing->get3DMinMaxDistance(&minDistance, &maxDistance);
	playing->getVolume(&volume);
	playing->getPitch(&pitch);
	playing->get3DSpread(&spread);
	playing->getMode(&mode);
	playing->getLoopCount(&loops);
	playing->getPaused(&paused);

	CHECK(position.x == Approx(4.0f));
	CHECK(position.y == Approx(5.0f));
	CHECK(position.z == Approx(6.0f));
	CHECK(minDistance == Approx(5.0f));
	CHECK(maxDistance == Approx(40.0f));
	CHECK(volume == Approx(0.25f));
	CHECK(pitch == Approx(1.5f));
	CHECK(spread == Approx(90.0f));
	CHECK((mode & FMOD_LOOP_NORMAL) != 0);
	CHECK((mode & FMOD_3D_LINEARSQUAREROLLOFF) != 0);
	CHECK(loops == -1);
	CHECK_FALSE(paused);

	// 15 s into the loop: played from its start, it would not get there within the limit
	CHECK(f.UpdateUntil([&]
		{
			unsigned int milliseconds = 0;
			playing->getPosition(&milliseconds, FMOD_TIMEUNIT_MS);
			return milliseconds >= 15000;
		}));
}

TEST_CASE("Stopping a loop while its file loads leaves nothing behind", "[fmod_audio]")
{
	const SoundType type = GENERATE(SoundType::SoundLooped3D, SoundType::StreamLooped3D, SoundType::SoundLooped2D);

	Fixture f;
	f.archive->SetGateOpen(false);

	const SoundIndex sound = f.audio->CreateSound(LoopFile, type);
	ChannelIndex channel = InvalidChannel;
	f.audio->PlaySound(sound, &channel);
	REQUIRE(f.audio->IsSoundLoading(sound));
	REQUIRE(channel != InvalidChannel);
	const ChannelIndex stopped = channel;

	f.audio->StopSound(&channel);
	CHECK(channel == InvalidChannel);
	CHECK_FALSE(f.Channel(stopped).IsInUse());

	f.archive->SetGateOpen(true);
	REQUIRE(f.UpdateUntil([&] { return !f.audio->IsSoundLoading(sound); }));
	f.audio->Update(Vector3::Zero, 0.0f);
	CHECK(f.PlayingChannels(sound) == 0);

	// The loaded file still serves the next one who wants it
	f.audio->PlaySound(sound, &channel);
	REQUIRE(channel != InvalidChannel);
	CHECK(f.WaitForStart(channel));
}

TEST_CASE("A stream starts again right after it was stopped", "[fmod_audio]")
{
	// A stopped stream winds back in the background and refuses to play until it is done
	Fixture f;
	const SoundIndex sound = f.audio->CreateSound(LoopFile, SoundType::StreamLooped3D);
	ChannelIndex channel = InvalidChannel;
	f.audio->PlaySound3D(sound, &channel, Vector3::Zero, 5.0f, 40.0f);
	REQUIRE(f.WaitForStart(channel));

	f.audio->StopSound(&channel);
	f.audio->PlaySound3D(sound, &channel, Vector3::Zero, 5.0f, 40.0f);
	REQUIRE(channel != InvalidChannel);
	CHECK(f.WaitForStart(channel));
	CHECK(f.PlayingChannels(sound) == 1);
}

TEST_CASE("A loop keeps its channel against lesser sounds while its file loads", "[fmod_audio]")
{
	Fixture f;
	f.archive->SetGateOpen(false);

	ChannelIndex loop = InvalidChannel;
	f.audio->PlaySound(f.audio->CreateSound(LoopFile, SoundType::StreamLooped3D), &loop, 2.0f);
	REQUIRE(loop != InvalidChannel);

	const SoundIndex shot = f.audio->CreateSound(ShotFile, SoundType::Sound2D);
	for (int i = 0; i < 2 * MaximumSoundChannels; ++i)
	{
		ChannelIndex channel = InvalidChannel;
		f.audio->PlaySound(shot, &channel);
		CHECK(channel != loop);
	}

	f.archive->SetGateOpen(true);
	CHECK(f.WaitForStart(loop));
}

TEST_CASE("A loop whose file turns out to be broken gives its channel back", "[fmod_audio]")
{
	Fixture f;
	ChannelIndex channel = InvalidChannel;
	f.archive->SetGateOpen(false);
	f.audio->PlaySound(f.audio->CreateSound(BrokenFile, SoundType::SoundLooped3D), &channel);
	REQUIRE(channel != InvalidChannel);

	f.archive->SetGateOpen(true);
	CHECK(f.UpdateUntil([&] { return !f.Channel(channel).IsInUse(); }));
}

TEST_CASE("A fade-out requested while the file loads still ends the sound", "[fmod_audio]")
{
	// The login music, when the player enters the world right away
	Fixture f;
	f.archive->SetGateOpen(false);
	ChannelIndex channel = InvalidChannel;
	f.audio->PlaySound(f.audio->CreateSound(LoopFile, SoundType::SoundLooped2D), &channel);
	REQUIRE(channel != InvalidChannel);
	f.audio->FadeChannel(channel, 1.0f, 0.0f, 0.05f, true);
	CHECK(f.Channel(channel).IsInUse());

	f.archive->SetGateOpen(true);
	CHECK(f.UpdateUntil([&] { return !f.Channel(channel).IsInUse(); }));
}
