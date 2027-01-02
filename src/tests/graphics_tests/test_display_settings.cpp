// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "graphics/display_settings.h"

#include <algorithm>

using namespace mmo;

namespace
{
	constexpr uint64 MiB = 1024ull * 1024ull;

	GpuInfo Dedicated(const uint32 vendor, const uint64 vramMiB)
	{
		GpuInfo gpu;
		gpu.vendorId = vendor;
		gpu.deviceId = 0x1234;
		gpu.dedicatedVideoMemory = vramMiB * MiB;
		return gpu;
	}

	GpuInfo Integrated(const uint32 vendor, const uint32 device, const uint64 carveOutMiB)
	{
		GpuInfo gpu = Dedicated(vendor, carveOutMiB);
		gpu.deviceId = device;
		gpu.integrated = true;
		return gpu;
	}
}

TEST_CASE("Graphics preset recommendation follows the GPU class", "[display_settings]")
{
	SECTION("Software rasterizers get Low")
	{
		GpuInfo warp = Dedicated(gpu_vendor::Microsoft, 0);
		CHECK(RecommendGraphicsPreset(warp, 1920, 1080) == graphics_preset::Low);

		GpuInfo software = Dedicated(gpu_vendor::Nvidia, 8192);
		software.software = true;
		CHECK(RecommendGraphicsPreset(software, 1920, 1080) == graphics_preset::Low);
	}

	SECTION("Unknown adapters get Medium")
	{
		CHECK(RecommendGraphicsPreset(GpuInfo{}, 1920, 1080) == graphics_preset::Medium);
	}

	SECTION("Integrated GPUs get Low unless they are known to be strong")
	{
		CHECK(RecommendGraphicsPreset(Integrated(gpu_vendor::Intel, 0x9A49, 128), 1920, 1080) == graphics_preset::Low);
		CHECK(RecommendGraphicsPreset(Integrated(gpu_vendor::Amd, 0x150E, 512), 1920, 1080) == graphics_preset::Medium);
	}

	SECTION("A large firmware carve-out does not make an integrated GPU look dedicated")
	{
		CHECK(RecommendGraphicsPreset(Integrated(gpu_vendor::Amd, 0x150E, 4096), 1920, 1080) == graphics_preset::Medium);
	}

	SECTION("Unflagged integrated GPUs are recognized by their tiny carve-out")
	{
		CHECK(RecommendGraphicsPreset(Dedicated(gpu_vendor::Intel, 128), 1920, 1080) == graphics_preset::Low);
	}

	SECTION("Dedicated GPUs are graded by video memory")
	{
		CHECK(RecommendGraphicsPreset(Dedicated(gpu_vendor::Nvidia, 1024), 1920, 1080) == graphics_preset::Low);
		CHECK(RecommendGraphicsPreset(Dedicated(gpu_vendor::Nvidia, 2048), 1920, 1080) == graphics_preset::Medium);
		CHECK(RecommendGraphicsPreset(Dedicated(gpu_vendor::Amd, 4096), 1920, 1080) == graphics_preset::High);
		CHECK(RecommendGraphicsPreset(Dedicated(gpu_vendor::Nvidia, 12288), 1920, 1080) == graphics_preset::Ultra);
	}

	SECTION("Displays above 1440p cost one step, but never below Low")
	{
		CHECK(RecommendGraphicsPreset(Dedicated(gpu_vendor::Nvidia, 12288), 2560, 1440) == graphics_preset::Ultra);
		CHECK(RecommendGraphicsPreset(Dedicated(gpu_vendor::Nvidia, 12288), 3840, 2160) == graphics_preset::High);
		CHECK(RecommendGraphicsPreset(Integrated(gpu_vendor::Intel, 0x9A49, 128), 3840, 2160) == graphics_preset::Low);
	}
}

TEST_CASE("Frame pacer limits the frame rate", "[display_settings]")
{
	using Clock = FramePacer::Clock;
	using namespace std::chrono;

	FramePacer pacer;
	const Clock::time_point start{};

	SECTION("Unlimited never waits")
	{
		CHECK(pacer.NextFrameStart(start, 0.0f) == start);
		CHECK(pacer.NextFrameStart(start + milliseconds(1), 0.0f) == start + milliseconds(1));
	}

	SECTION("Fast frames wait for the interval, measured from the previous deadline")
	{
		CHECK(pacer.NextFrameStart(start, 50.0f) == start);
		CHECK(pacer.NextFrameStart(start + milliseconds(5), 50.0f) == start + milliseconds(20));
		CHECK(pacer.NextFrameStart(start + milliseconds(26), 50.0f) == start + milliseconds(40));
	}

	SECTION("A slow frame starts the next one at once without rushing the ones after it")
	{
		pacer.NextFrameStart(start, 50.0f);
		CHECK(pacer.NextFrameStart(start + milliseconds(100), 50.0f) == start + milliseconds(100));
		CHECK(pacer.NextFrameStart(start + milliseconds(101), 50.0f) == start + milliseconds(120));
	}
}

TEST_CASE("A frame rate limit below the target does not lower the resolution", "[display_settings]")
{
	CHECK(GetDynamicResolutionTarget(60.0f, 0.0f) == 60.0f);
	CHECK(GetDynamicResolutionTarget(60.0f, 144.0f) == 60.0f);
	CHECK(GetDynamicResolutionTarget(60.0f, 30.0f) == 30.0f);

	// Off stays off, whatever the limit
	CHECK(GetDynamicResolutionTarget(0.0f, 30.0f) == 0.0f);

	// A GPU that takes its time because it may: 20 ms of work in the 33 ms of a limited frame
	DynamicResolutionController controller;
	controller.SetTargetFps(GetDynamicResolutionTarget(60.0f, 30.0f));
	for (int i = 0; i < 300; ++i)
	{
		controller.Update(1.0 / 30.0, 5.0, 20.0);
	}
	CHECK(controller.GetScale() == 1.0f);
}

TEST_CASE("Dynamic resolution holds the target frame rate", "[display_settings]")
{
	DynamicResolutionController controller;

	// Feeds a number of seconds worth of frames with the given GPU and CPU time. Returns whether the scale changed.
	const auto feed = [&controller](const double seconds, const double gpuMs, const double cpuMs = 5.0)
	{
		bool changed = false;
		const double frameSeconds = std::max(gpuMs, cpuMs) / 1000.0;
		for (double t = 0.0; t < seconds; t += frameSeconds)
		{
			changed |= controller.Update(frameSeconds, cpuMs, gpuMs);
		}
		return changed;
	};

	SECTION("Disabled keeps the full scale")
	{
		CHECK_FALSE(feed(5.0, 100.0));
		CHECK(controller.GetScale() == 1.0f);
	}

	SECTION("A slow GPU lowers the scale step by step down to the minimum")
	{
		controller.SetTargetFps(60.0f);
		CHECK(feed(1.1, 18.0));
		CHECK(controller.GetScale() == Approx(0.9f));

		feed(20.0, 18.0);
		CHECK(controller.GetScale() == Approx(DynamicResolutionController::MinScale));
	}

	SECTION("A much too slow GPU gets the scale that fits at once")
	{
		// Every step costs a visible hitch. 30 ms at full scale are 14.7 ms at 0.7.
		controller.SetTargetFps(60.0f);
		CHECK(feed(1.1, 30.0));
		CHECK(controller.GetScale() == Approx(0.7f));
	}

	SECTION("The hitch of a change does not cause the next one")
	{
		controller.SetTargetFps(60.0f);
		CHECK(feed(1.1, 18.0));
		const float scale = controller.GetScale();

		bool changed = false;
		for (int i = 0; i < 4; ++i)
		{
			changed |= controller.Update(0.045, 40.0, 40.0);
		}
		CHECK_FALSE(changed);
		CHECK_FALSE(feed(3.0, 14.5));
		CHECK(controller.GetScale() == scale);
	}

	SECTION("A frame that waits for the CPU keeps the scale")
	{
		// A lower resolution would not make it faster, but every step costs a visible hitch.
		controller.SetTargetFps(60.0f);
		CHECK_FALSE(feed(10.0, 16.0, 20.0));
		CHECK_FALSE(feed(10.0, 15.0, 30.0));
		CHECK(controller.GetScale() == 1.0f);

		// Once the GPU is clearly the slower one, it steps down again. The half second under way still counts frames
		// from before.
		CHECK(feed(1.6, 30.0, 20.0));
		CHECK(controller.GetScale() < 1.0f);
	}

	SECTION("A GPU that misses the target by itself gets a lower scale however slow the CPU is")
	{
		// Another program takes power from both. The CPU also waits for the GPU, so it looks just as slow.
		controller.SetTargetFps(60.0f);
		CHECK(feed(1.1, 19.4, 21.0));
		const float scale = controller.GetScale();
		CHECK(scale == Approx(0.8f));

		// From then on the GPU holds it, and the rest is up to the CPU
		CHECK_FALSE(feed(10.0, 15.0, 21.0));
		CHECK(controller.GetScale() == scale);
	}

	SECTION("A CPU that could hold the target does not keep the scale of a GPU that cannot")
	{
		controller.SetTargetFps(60.0f);
		CHECK(feed(1.1, 18.0, 17.0));
		CHECK(controller.GetScale() == Approx(0.9f));

		// Both almost make it. Together they still miss it, and only the GPU can be helped.
		bool changed = false;
		for (int frame = 0; frame < 120; ++frame)
		{
			changed |= controller.Update(0.019, 15.0, 15.0);
		}
		CHECK(changed);
	}

	SECTION("Headroom raises the scale back, but only if the bigger frame fits")
	{
		controller.SetTargetFps(60.0f);
		feed(1.1, 18.0);
		REQUIRE(controller.GetScale() == Approx(0.9f));

		// 13 ms is headroom at 0.9, but predicts 16 ms at full scale, above 85% of the 16.7 ms budget: stay.
		feed(12.0, 13.0);
		CHECK(controller.GetScale() == Approx(0.9f));

		feed(DynamicResolutionController::MinRaiseWindows * 0.5 + 0.6, 8.0);
		CHECK(controller.GetScale() == 1.0f);
	}

	SECTION("Nothing changes while the target is held")
	{
		// Every step costs a visible hitch, and the player asked for a frame rate, not for headroom.
		controller.SetTargetFps(60.0f);
		CHECK_FALSE(feed(10.0, 16.5));
		CHECK(controller.GetScale() == 1.0f);

		// VSync turns a few slow frames into missed ones
		bool changed = false;
		for (int frame = 0; frame < 120; ++frame)
		{
			changed |= controller.Update(frame % 10 == 0 ? 2.0 / 60.0 : 1.0 / 60.0, 5.0, 14.5);
		}
		CHECK(changed);
	}

	SECTION("A raise that had to be taken back is tried again later and later")
	{
		controller.SetTargetFps(60.0f);
		feed(1.1, 18.0);
		REQUIRE(controller.GetScale() == Approx(0.9f));

		// How long it takes until the scale goes up although a frame at 0.9 is cheap
		const auto raise = [&controller]()
		{
			double seconds = 0.0;
			while (controller.GetScale() < 1.0f)
			{
				controller.Update(0.01, 5.0, 8.0);
				seconds += 0.01;
			}
			return seconds;
		};

		// The time right after a change does not count
		const double first = raise();
		feed(1.2 + DynamicResolutionController::SettleSeconds, 18.0);
		REQUIRE(controller.GetScale() == Approx(0.9f));
		const double second = raise();
		CHECK(second > first * 1.5);

		// Once a raise lasts, the next one comes as soon as the first. The half second under way still counts fast frames.
		feed(15.0, 8.0);
		feed(1.6, 18.0);
		REQUIRE(controller.GetScale() == Approx(0.9f));
		CHECK(raise() < first * 1.3);
	}

	SECTION("Disabling restores the full scale at once")
	{
		controller.SetTargetFps(60.0f);
		feed(1.1, 18.0);
		controller.SetTargetFps(0.0f);
		CHECK(controller.Update(0.01, 5.0, 30.0));
		CHECK(controller.GetScale() == 1.0f);
	}
}
