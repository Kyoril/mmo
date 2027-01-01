// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "material_shader_refresher.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iterator>

#include "assets/asset_registry.h"
#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "graphics/graphics_device.h"
#include "graphics/material.h"
#include "graphics/material_serializer.h"
#include "graphics/shader_compiler.h"
#include "log/default_log_levels.h"
#include "material_graph/material_graph.h"
#include "material_graph/material_graph_hash.h"
#include "material_graph/material_shader_build.h"

namespace mmo
{
	struct MaterialShaderRefresher::Check
	{
		MaterialGraph graph;
		ShaderBuildInfo expected;
	};

	struct MaterialShaderRefresher::BackgroundBuild
	{
		BackgroundBuild(const String& path, ShaderCompiler& compiler)
			: material(path)
			, build(compiler)
		{
		}

		Material material;
		Check check;
		MaterialShaderBuild build;
		/// Variants not compiled yet. The results are read once it is zero.
		std::atomic<size_t> remaining { 0 };
	};

	MaterialShaderRefresher::MaterialShaderRefresher(const std::filesystem::path& dataPath)
		: m_cache(dataPath / "Cache" / "Shaders")
	{
	}

	MaterialShaderRefresher::~MaterialShaderRefresher()
	{
		{
			std::scoped_lock lock { m_queueMutex };
			m_stopping = true;
			m_queue.clear();
		}
		m_queueChanged.notify_all();

		for (std::thread& thread : m_threads)
		{
			thread.join();
		}
	}

	bool MaterialShaderRefresher::CheckMaterial(const Material& material, const std::span<const uint8> fileBytes, Check& check)
	{
		std::vector<uint8> graphChunk;
		if (!ReadMaterialGraphChunk(fileBytes, graphChunk))
		{
			// Without a graph there is nothing to build from: the stored shaders are all there is.
			return false;
		}

		if (!LoadMaterialGraph(graphChunk, check.graph))
		{
			WLOG("Material " << material.GetName() << ": unable to load its graph, using the stored shaders");
			return false;
		}

		if (!CollectFunctionHashes(check.graph, check.expected.functions))
		{
			WLOG("Material " << material.GetName() << ": a material function is missing, using the stored shaders");
			return false;
		}

		if (!m_compiler)
		{
			m_compiler = GraphicsDevice::Get().CreateShaderCompiler();
		}

		const std::string_view platform = m_compiler->GetPlatform();
		check.expected.graphHash = ComputeGraphHash(check.graph);
		const ShaderBuildInfo* stored = material.GetShaderBuildInfo(platform);
		return !stored || !IsShaderBuildCurrent(*stored, platform, check.expected.graphHash, check.expected.functions);
	}

	void MaterialShaderRefresher::Refresh(Material& material, const std::span<const uint8> fileBytes)
	{
		Check check;
		if (!CheckMaterial(material, fileBytes, check))
		{
			return;
		}

		// Already on its way: waiting for it is faster than compiling it once more.
		const String materialPath(material.GetName());
		while (IsCompiling(materialPath))
		{
			if (!Update())
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
		}

		const std::string_view platform = m_compiler->GetPlatform();
		if (m_cache.TryLoad(materialPath, platform, check.expected, material))
		{
			return;
		}

		ILOG("Material " << materialPath << ": " << platform << " shaders are missing or out of date, compiling");
		const MaterialShaderBuildResult result = BuildMaterialShaders(material, check.graph, *m_compiler);
		if (!result.cookable)
		{
			return;
		}

		for (const String& variant : result.failedVariants)
		{
			WLOG("Material " << materialPath << ": shader variant " << variant << " failed to compile");
		}

		m_cache.Store(materialPath, platform, material);
	}

	void MaterialShaderRefresher::Warm(const String& materialPath)
	{
		if (!m_compiler)
		{
			m_compiler = GraphicsDevice::Get().CreateShaderCompiler();
		}
		if (!m_compiler->IsThreadSafe() || !m_warmed.insert(materialPath).second)
		{
			return;
		}

		const std::unique_ptr<std::istream> file = AssetRegistry::OpenFile(materialPath);
		if (!file)
		{
			return;
		}
		const std::vector<char> bytes { std::istreambuf_iterator<char>(*file), std::istreambuf_iterator<char>() };

		auto build = std::make_unique<BackgroundBuild>(materialPath, *m_compiler);
		io::MemorySource source { bytes.data(), bytes.data() + bytes.size() };
		io::Reader reader { source };
		MaterialDeserializer deserializer { build->material };
		if (!deserializer.Read(reader) ||
			!CheckMaterial(build->material, std::span(reinterpret_cast<const uint8*>(bytes.data()), bytes.size()), build->check))
		{
			return;
		}

		const std::string_view platform = m_compiler->GetPlatform();
		if (m_cache.TryLoad(materialPath, platform, build->check.expected, build->material) ||
			!build->build.Begin(materialPath, build->check.graph))
		{
			return;
		}

		ILOG("Material " << materialPath << ": " << platform << " shaders are missing or out of date, compiling in the background");
		build->remaining = build->build.GetVariantCount();
		{
			std::scoped_lock lock { m_queueMutex };
			for (size_t i = 0; i < build->build.GetVariantCount(); ++i)
			{
				m_queue.emplace_back(build.get(), i);
			}
		}
		m_builds.emplace(materialPath, std::move(build));
		m_queueChanged.notify_all();

		if (m_threads.empty())
		{
			// Half of the cores, so that drawing and reading go on.
			const size_t count = std::clamp<size_t>(std::thread::hardware_concurrency() / 2, 1, 12);
			for (size_t i = 0; i < count; ++i)
			{
				m_threads.emplace_back([this]() { CompileQueued(); });
			}
		}
	}

	bool MaterialShaderRefresher::Update()
	{
		bool finished = false;
		for (auto it = m_builds.begin(); it != m_builds.end();)
		{
			BackgroundBuild& build = *it->second;
			if (build.remaining.load(std::memory_order_acquire) > 0)
			{
				++it;
				continue;
			}

			const MaterialShaderBuildResult result = build.build.Finish(build.material, build.check.graph);
			for (const String& variant : result.failedVariants)
			{
				WLOG("Material " << it->first << ": shader variant " << variant << " failed to compile");
			}
			if (result.cookable)
			{
				m_cache.Store(it->first, m_compiler->GetPlatform(), build.material);
			}
			it = m_builds.erase(it);
			finished = true;
		}
		return finished;
	}

	void MaterialShaderRefresher::CompileQueued()
	{
		for (;;)
		{
			std::pair<BackgroundBuild*, size_t> variant;
			{
				std::unique_lock lock { m_queueMutex };
				m_queueChanged.wait(lock, [this]() { return m_stopping || !m_queue.empty(); });
				if (m_stopping)
				{
					return;
				}
				variant = m_queue.front();
				m_queue.pop_front();
			}

			variant.first->build.CompileVariant(variant.second);

			// The main thread may destroy the build as soon as nothing remains.
			variant.first->remaining.fetch_sub(1, std::memory_order_acq_rel);
		}
	}
}
