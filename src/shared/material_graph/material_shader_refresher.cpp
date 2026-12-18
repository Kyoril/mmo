// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "material_shader_refresher.h"

#include <vector>

#include "graphics/graphics_device.h"
#include "graphics/material.h"
#include "graphics/shader_compiler.h"
#include "log/default_log_levels.h"
#include "material_graph/material_graph.h"
#include "material_graph/material_graph_hash.h"
#include "material_graph/material_shader_build.h"

namespace mmo
{
	MaterialShaderRefresher::MaterialShaderRefresher(const std::filesystem::path& dataPath)
		: m_cache(dataPath / "Cache" / "Shaders")
	{
	}

	MaterialShaderRefresher::~MaterialShaderRefresher() = default;

	void MaterialShaderRefresher::Refresh(Material& material, const std::span<const uint8> fileBytes)
	{
		std::vector<uint8> graphChunk;
		if (!ReadMaterialGraphChunk(fileBytes, graphChunk))
		{
			// Without a graph there is nothing to build from: the stored shaders are all there is.
			return;
		}

		MaterialGraph graph;
		if (!LoadMaterialGraph(graphChunk, graph))
		{
			WLOG("Material " << material.GetName() << ": unable to load its graph, using the stored shaders");
			return;
		}

		ShaderBuildInfo expected;
		if (!CollectFunctionHashes(graph, expected.functions))
		{
			WLOG("Material " << material.GetName() << ": a material function is missing, using the stored shaders");
			return;
		}

		if (!m_compiler)
		{
			m_compiler = GraphicsDevice::Get().CreateShaderCompiler();
		}

		const std::string_view platform = m_compiler->GetPlatform();
		expected.graphHash = ComputeGraphHash(graph);
		if (const ShaderBuildInfo* stored = material.GetShaderBuildInfo(platform);
			stored && IsShaderBuildCurrent(*stored, platform, expected.graphHash, expected.functions))
		{
			return;
		}

		const String materialPath(material.GetName());
		if (m_cache.TryLoad(materialPath, platform, expected, material))
		{
			return;
		}

		ILOG("Material " << materialPath << ": " << platform << " shaders are missing or out of date, compiling");
		const MaterialShaderBuildResult result = BuildMaterialShaders(material, graph, *m_compiler);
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
}
