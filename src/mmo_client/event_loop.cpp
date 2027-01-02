// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "event_loop.h"
#include "frame_pacing.h"

#include "base/clock.h"
#include "base/profiler.h"
#include "graphics/graphics_device.h"
#include "log/default_log.h"

#include <algorithm>
#include <chrono>

namespace mmo
{
	// Static signal member definitions — defined here once for all platforms.
	signal<void(float deltaSeconds, GameTime timestamp)> EventLoop::Idle;
	signal<void()> EventLoop::Paint;
	signal<bool(int32, bool)> EventLoop::KeyDown;
	signal<bool(uint16)> EventLoop::KeyChar;
	signal<bool(int32)> EventLoop::KeyUp;
	signal<bool(EMouseButton, int32, int32)> EventLoop::MouseDown;
	signal<bool(EMouseButton, int32, int32)> EventLoop::MouseUp;
	signal<bool(int32, int32)> EventLoop::MouseMove;
	signal<bool(int32)> EventLoop::MouseWheel;

	void EventLoop::Initialize()
	{
	}

	void EventLoop::Destroy()
	{
	}

	void EventLoop::Run()
	{
		auto lastIdle = GetAsyncTimeMs();

		// The frame delta comes from a microsecond clock: GetAsyncTimeMs counts whole milliseconds, which at
		// 90 fps rounds every frame's movement step by up to +-9 % and makes walking judder slightly.
		auto lastIdlePrecise = std::chrono::steady_clock::now();

		auto& gx = GraphicsDevice::Get();
		const auto gxWindow = gx.GetAutoCreatedWindow();

		// What the display had shown at the last frame, for the profiler
		uint32 shownFrames = 0;
		uint32 refreshes = 0;
		bool hasDisplayStatistics = false;

		while (true)
		{
			if (!ProcessOsInput())
			{
				break;
			}

			auto currentTime = GetAsyncTimeMs();
			const auto currentPrecise = std::chrono::steady_clock::now();
			auto timePassed = std::chrono::duration<float>(currentPrecise - lastIdlePrecise).count();
			lastIdle = currentTime;
			lastIdlePrecise = currentPrecise;

			// Emit log entries buffered by worker/streaming threads (the log signal itself
			// is main-thread-only, see Log::Emit).
			g_DefaultLog.FlushBuffered();

			// The frame is bracketed here rather than inside a game state, so the profiler (and the
			// perf overlay) works in every state, not only while in the world.
			Profiler& profiler = Profiler::GetInstance();
			const bool profiling = profiler.IsEnabled();

			// The frame rate threshold judges the GPU by its frame time, so the timer also runs for it.
			const bool gpuTiming = profiling || FramePacing::NeedsGpuTiming();
			if (profiling)
			{
				profiler.BeginFrame();

				// Counters of the frame that was just presented. The batch count is latched by the
				// render window right before Present, the GPU time resolves a few frames late.
				profiler.SetCounter("Batches", static_cast<double>(gx.GetBatchCount()));
				if (const double gpuMs = gx.GetLastFrameGpuTimeMs(); gpuMs >= 0.0)
				{
					profiler.SetCounter("GPU frame (ms)", gpuMs);
				}

				// With VSync this is what the player sees of slow frames
				const uint32 lastShownFrames = shownFrames;
				const uint32 lastRefreshes = refreshes;
				const bool hadDisplayStatistics = hasDisplayStatistics;
				hasDisplayStatistics = gxWindow->GetDisplayStatistics(shownFrames, refreshes);
				if (hasDisplayStatistics && hadDisplayStatistics)
				{
					profiler.SetCounter("Display refreshes", static_cast<double>(refreshes - lastRefreshes));
					profiler.SetCounter("Display refreshes without a new frame",
						std::max(0.0, static_cast<double>(refreshes - lastRefreshes) - static_cast<double>(shownFrames - lastShownFrames)));
				}
			}

			if (gpuTiming)
			{
				gx.BeginFrameGpuTimer();
			}

			Idle(timePassed, currentTime);

			gx.Reset();

			gxWindow->Activate();
			gxWindow->Clear(mmo::ClearFlags::All);

			Paint();

			if (gpuTiming)
			{
				gx.EndFrameGpuTimer();
			}

			// The CPU's share of the frame ends here: Present and the frame rate limit only wait.
			const double cpuMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - currentPrecise).count();

			if (profiling)
			{
				profiler.EndFrame();
			}

			{
				// Attributed to the next frame, as EndFrame already ran. Present blocks when the GPU
				// is behind (or on VSync), so this is the clearest "GPU-bound" signal on the CPU side.
				PROFILE_SCOPE("Present");
				gxWindow->Update();
			}

			{
				// Waits out the rest of the frame under a frame rate limit; also attributed to the next frame.
				PROFILE_SCOPE("Frame limit");
				FramePacing::EndFrame(*gxWindow, timePassed, cpuMilliseconds, gpuTiming ? gx.GetLastFrameGpuWorkMs() : -1.0);
			}
		}
	}
}
