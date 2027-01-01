// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_benchmark_job.h"

#include "main_window.h"
#include "editors/world_editor/edit_modes/procedural_edit_mode.h"
#include "editors/world_editor/world_editor_instance.h"

#include "base/profiler.h"
#include "graphics/graphics_device.h"
#include "log/default_log_levels.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <functional>
#include <map>
#include <numeric>
#include <vector>

namespace mmo
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		double ToMs(const Clock::duration duration)
		{
			return std::chrono::duration<double, std::milli>(duration).count();
		}

		/// UTC milliseconds, so that an external stack sampler can tell the phases apart.
		int64 GetUtcMs()
		{
			return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		}

		/// Draws frames until done returns true (asked after each frame with the seconds since the start).
		nlohmann::json RunPhase(MainWindow& mainWindow, const std::string& name, const std::function<bool(double)>& done)
		{
			Profiler& profiler = Profiler::GetInstance();
			auto& gx = GraphicsDevice::Get();

			nlohmann::json phase;
			phase["name"] = name;
			phase["startUtcMs"] = GetUtcMs();

			std::vector<double> frames;
			std::map<std::string, double> scopes;
			double gpuSum = 0.0;
			const auto start = Clock::now();
			double seconds = 0.0;
			do
			{
#ifdef _WIN32
				// The window stays responsive for the system.
				MSG msg;
				while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
				{
					if (msg.message != WM_PAINT)
					{
						TranslateMessage(&msg);
						DispatchMessage(&msg);
					}
				}
#endif
				profiler.BeginFrame();
				gx.BeginFrameGpuTimer();
				const auto frameStart = Clock::now();
				mainWindow.DrawFrame();
				const double frameMs = ToMs(Clock::now() - frameStart);
				gx.EndFrameGpuTimer();
				profiler.EndFrame();

				frames.push_back(frameMs);
				gpuSum += gx.GetLastFrameGpuTimeMs();
				for (const PerformanceMetric& metric : profiler.GetMetrics())
				{
					scopes[metric.name] += metric.totalTimeMs;
				}
				seconds = ToMs(Clock::now() - start) / 1000.0;
			} while (!done(seconds));

			phase["endUtcMs"] = GetUtcMs();
			phase["seconds"] = seconds;
			phase["frames"] = frames.size();
			phase["meanMs"] = std::accumulate(frames.begin(), frames.end(), 0.0) / static_cast<double>(frames.size());
			phase["gpuMeanMs"] = gpuSum / static_cast<double>(frames.size());
			std::ranges::sort(frames);
			phase["medianMs"] = frames[frames.size() / 2];
			phase["p95Ms"] = frames[frames.size() * 95 / 100];
			phase["maxMs"] = frames.back();
			for (const auto& [scope, total] : scopes)
			{
				phase["scopesMs"][scope] = total / static_cast<double>(frames.size());
			}

			ILOG("benchmark " << name << ": " << frames.size() << " frames in " << seconds << " s, median " << phase["medianMs"].get<double>()
				<< " ms, longest " << frames.back() << " ms");
			return phase;
		}
	}

	bool BenchmarkWorldJob(MainWindow& mainWindow, const WorldBenchmarkSettings& settings)
	{
		Profiler::GetInstance().SetEnabled(true);

		nlohmann::json results;
		nlohmann::json& phases = results["phases"] = nlohmann::json::array();

		// The editor's own first frames (fonts, dock layout, asset browser) are not the world's.
		phases.push_back(RunPhase(mainWindow, "empty", [](const double seconds) { return seconds > 1.0; }));

		const int64 openUtc = GetUtcMs();
		const auto openStart = Clock::now();
		if (!mainWindow.OpenAsset(settings.world) || !WorldEditorInstance::GetLastCreated())
		{
			ELOG("--benchmark-world: failed to open " << settings.world);
			return false;
		}
		WorldEditorInstance& world = *WorldEditorInstance::GetLastCreated();
		phases.push_back({ { "name", "open" }, { "startUtcMs", openUtc }, { "endUtcMs", GetUtcMs() }, { "seconds", ToMs(Clock::now() - openStart) / 1000.0 } });
		ILOG("benchmark open: " << ToMs(Clock::now() - openStart) << " ms");

		if (settings.view)
		{
			world.SetViewpoint(*settings.view);
		}

		phases.push_back(RunPhase(mainWindow, "stream", [&world](const double seconds) { return world.IsStreamingFinished() || seconds > 180.0; }));

		// Shaders and textures of the first full view.
		phases.push_back(RunPhase(mainWindow, "settle", [](const double seconds) { return seconds > 2.0; }));

		const auto forPhase = [&settings](const double seconds) { return seconds > settings.secondsPerPhase; };
		phases.push_back(RunPhase(mainWindow, "view", forPhase));

		world.SetEditMode(world.GetProceduralEditMode());
		phases.push_back(RunPhase(mainWindow, "procedural", forPhase));

		world.GetProceduralEditMode()->SetLiveRebuild(true);
		phases.push_back(RunPhase(mainWindow, "procedural live", forPhase));
		world.GetProceduralEditMode()->SetLiveRebuild(false);
		world.SetEditMode(nullptr);

		std::ofstream file(settings.output, std::ios::trunc);
		file << results.dump(1, '\t');
		return static_cast<bool>(file);
	}
}
