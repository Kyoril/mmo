// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "particle_benchmark_job.h"

#include "assets/asset_registry.h"
#include "base/profiler.h"
#include "base/task_system.h"
#include "binary_io/reader.h"
#include "binary_io/stream_source.h"
#include "deferred_shading/deferred_renderer.h"
#include "graphics/graphics_device.h"
#include "log/default_log_levels.h"
#include "math/degree.h"
#include "nlohmann/json.hpp"
#include "scene_graph/camera.h"
#include "scene_graph/entity.h"
#include "scene_graph/light.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/mesh.h"
#include "scene_graph/octree_scene.h"
#include "scene_graph/particle_emitter.h"
#include "scene_graph/particle_emitter_serializer.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <map>
#include <vector>

namespace mmo
{
	namespace
	{
		using json = nlohmann::json;
		using Clock = std::chrono::high_resolution_clock;

		constexpr float FrameTime = 1.0f / 60.0f;

		double MillisecondsSince(const Clock::time_point& start)
		{
			return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
		}

		/// @brief Collects one value per frame and reports the median, which a single hitch does not move.
		class Samples final
		{
		public:
			void Add(const std::string& name, const double value)
			{
				m_values[name].push_back(value);
			}

			[[nodiscard]] double GetMedian(const std::string& name) const
			{
				const auto it = m_values.find(name);
				if (it == m_values.end() || it->second.empty())
				{
					return 0.0;
				}

				std::vector<double> values = it->second;
				std::ranges::nth_element(values, values.begin() + values.size() / 2);
				return values[values.size() / 2];
			}

			[[nodiscard]] json ToJson() const
			{
				json result = json::object();
				for (const auto& [name, values] : m_values)
				{
					result[name] = GetMedian(name);
				}
				return result;
			}

		private:
			std::map<std::string, std::vector<double>> m_values;
		};

		bool LoadEffect(const String& fileName, ParticleSystemParameters& parameters)
		{
			const auto file = AssetRegistry::OpenFile(fileName);
			if (!file)
			{
				return false;
			}

			io::StreamSource source(*file);
			io::Reader reader(source);
			return ParticleSystemSerializer().Deserialize(parameters, reader) && !parameters.emitters.empty();
		}

		bool Benchmark(const json& run, json& results)
		{
			const auto effectFiles = run.value("effects", std::vector<String>());
			const uint32 copies = std::max(1u, run.value("copies", 1u));
			const uint32 width = run.value("width", 1920u);
			const uint32 height = run.value("height", 1080u);
			const float spacing = run.value("spacing", 2.5f);
			const float distance = run.value("distance", 6.0f);
			const float behind = std::clamp(run.value("behind", 0.0f), 0.0f, 1.0f);
			const uint32 frames = std::max(30u, run.value("frames", 240u));

			std::vector<ParticleSystemParameters> loaded;
			for (const String& fileName : effectFiles)
			{
				ParticleSystemParameters parameters;
				if (!LoadEffect(fileName, parameters))
				{
					ELOG("Particle benchmark: cannot load effect " << fileName);
					return false;
				}
				loaded.push_back(std::move(parameters));
			}

			// The scene of the game: unlike the plain one it leaves out what the camera does not see.
			OctreeScene scene;
			Camera* camera = scene.CreateCamera("BenchmarkCamera");
			SceneNode* cameraNode = scene.GetRootSceneNode().CreateChildSceneNode("BenchmarkCameraNode");
			cameraNode->AttachObject(*camera);
			cameraNode->SetPosition(Vector3(0.0f, 4.0f, 0.0f));
			cameraNode->LookAt(Vector3(0.0f, 0.5f, -distance - 6.0f), TransformSpace::World, -Vector3::UnitZ);
			camera->SetFOVy(Degree(60.0f));
			camera->SetNearClipDistance(0.1f);
			camera->SetFarClipDistance(500.0f);
			camera->SetAspectRatio(static_cast<float>(width) / static_cast<float>(height));

			Light& sun = scene.CreateLight("BenchmarkSun", LightType::Directional);
			scene.GetRootSceneNode().CreateChildSceneNode("BenchmarkSunNode")->AttachObject(sun);
			sun.SetDirection(Vector3(-0.5f, -1.0f, -0.4f).NormalizedCopy());
			sun.SetIntensity(0.4f);
			scene.SetPrimaryDirectionalLight(&sun);
			scene.SetAmbientColor(Vector3(0.05f, 0.065f, 0.1f));
			scene.SetFogEnabled(false);

			ParticleQuality quality;
			quality.density = run.value("density", 1.0f);
			quality.foreignDensity = run.value("foreign", 1.0f);
			scene.SetParticleQuality(quality);
			ParticleGeometry::SetComputeEnabled(run.value("compute", true));

			// Standing in rows of ten, like a raid.
			std::vector<ParticleSystem*> systems;
			const size_t total = loaded.size() * copies;
			const size_t behindCount = static_cast<size_t>(std::lround(static_cast<float>(total) * behind));
			for (size_t i = 0; i < total; ++i)
			{
				const String name = "BenchmarkEffect" + std::to_string(i);
				ParticleSystem* system = scene.CreateParticleEmitter(name);
				system->SetSystemParameters(loaded[i % loaded.size()]);

				const float x = (static_cast<float>(i % 10) - 4.5f) * spacing;
				const float z = distance + static_cast<float>(i / 10) * spacing;
				SceneNode* node = scene.GetRootSceneNode().CreateChildSceneNode(name + "Node");
				node->SetPosition(Vector3(x, 0.0f, i < behindCount ? z : -z));
				node->AttachObject(*system);
				system->SetAudience(run.contains("foreign") ? ParticleAudience::Foreign : ParticleAudience::World);
				system->Play();
				systems.push_back(system);
			}

			auto& gx = GraphicsDevice::Get();
			DeferredRenderer renderer(gx, scene, width, height);
			renderer.SetBloomQuality(2);

			// The run asks for its own number of workers instead of the editor's.
			TaskSystem::Get().Shutdown();
			if (const uint32 workers = run.value("workers", 8u); workers > 0)
			{
				TaskSystem::Get().Initialize(workers);
			}

			// Tells the scene that its effects are not to be updated while rendering.
			scene.UpdateSimulation();

			// One-shot effects start over when they are done, so that every frame has about the same number of particles.
			const auto simulate = [&scene, &systems](Samples* samples)
			{
				for (ParticleSystem* system : systems)
				{
					if (system->IsFinished())
					{
						system->Reset();
					}
				}

				const auto start = Clock::now();
				scene.UpdateParticles(FrameTime);
				if (samples)
				{
					samples->Add("cpu_update_ms", MillisecondsSince(start));

					size_t particles = 0;
					for (const ParticleSystem* system : systems)
					{
						particles += system->GetTotalParticleCount();
					}
					samples->Add("particles", static_cast<double>(particles));
				}
			};

			// Everything at a different point of its life.
			for (size_t i = 0; i < systems.size(); ++i)
			{
				const uint32 steps = static_cast<uint32>(i * 7 % 60);
				for (uint32 step = 0; step < steps; ++step)
				{
					systems[i]->PrepareSimulation(FrameTime);
					systems[i]->RunSimulation();
				}
			}

			Profiler& profiler = Profiler::GetInstance();
			profiler.SetEnabled(true);

			json result;
			result["name"] = run.value("name", String());
			result["systems"] = total;
			for (const bool withParticles : { true, false })
			{
				Samples samples;
				for (ParticleSystem* system : systems)
				{
					system->SetVisible(withParticles);
				}

				constexpr uint32 warmup = 20;
				for (uint32 frame = 0; frame < warmup + frames; ++frame)
				{
					Samples* target = frame >= warmup ? &samples : nullptr;
					profiler.BeginFrame();
					// A counter keeps its last value while nothing is drawn.
					profiler.SetCounter("Draws: Transparent group", 0.0);
					profiler.SetCounter("Tris (k): Transparent group", 0.0);
					gx.BeginFrameGpuTimer();
					simulate(target);

					const auto start = Clock::now();
					gx.Reset();
					gx.SetViewport(0, 0, width, height, 0.0f, 1.0f);
					camera->SetFillMode(FillMode::Solid);
					camera->InvalidateView();
					renderer.Render(scene, *camera);
					const double render = MillisecondsSince(start);
					gx.EndFrameGpuTimer();
					gx.FlushCommands();
					profiler.EndFrame();

					if (target)
					{
						target->Add("cpu_draw_ms", render);
						target->Add("gpu_ms", gx.GetLastFrameGpuTimeMs());
						for (const auto& [name, value] : profiler.GetCounters())
						{
							if (name.find("Transparent") != std::string::npos)
							{
								target->Add(name, value);
							}
						}
						for (const PerformanceMetric& metric : profiler.GetMetrics())
						{
							if (metric.name == "GPU: Transparent group" || metric.name == "Transparent group"
								|| metric.name.find("article") != std::string::npos)
							{
								target->Add(metric.name, metric.totalTimeMs);
							}
						}
					}

					// The next frame reads this one's timestamps. Without a pause the CPU runs away from the GPU.
					std::this_thread::sleep_for(std::chrono::milliseconds(2));
				}
				result[withParticles ? "with" : "without"] = samples.ToJson();
			}

			profiler.SetEnabled(false);
			TaskSystem::Get().Shutdown();
			TaskSystem::Get().Initialize();

			ILOG("Particle benchmark: " << result.dump());
			results.push_back(result);
			return true;
		}
	}

	bool BenchmarkParticlesJob(const String& jsonPath)
	{
		std::ifstream file(jsonPath, std::ios::binary);
		const json document = file ? json::parse(file, nullptr, false) : json();
		if (!document.is_object() || !document.contains("runs") || !document["runs"].is_array())
		{
			ELOG("Particle benchmark: " << jsonPath << " is not a JSON object with an array \"runs\"");
			return false;
		}

		bool succeeded = true;
		json results = json::array();
		for (const json& run : document["runs"])
		{
			succeeded = Benchmark(run, results) && succeeded;
		}

		if (const String output = document.value("output", String()); !output.empty())
		{
			std::ofstream(output, std::ios::trunc) << results.dump(1, '\t');
		}
		return succeeded;
	}
}
